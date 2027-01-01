// SPDX-License-Identifier: Apache-2.0
#include "vulkan/material_store.hpp"

#include "vulkan/image_use.hpp"

#include <algorithm>

namespace nf::ray::vulkan {
namespace {

constexpr std::uint32_t max_materials = 8192;
constexpr std::uint32_t pictures = max_material_pictures;

} // namespace

Result<std::unique_ptr<MaterialStore>>
MaterialStore::create(const Device& device, TextureStore& textures, const ShaderStore& shaders) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<MaterialStore> store(new MaterialStore(device, textures, shaders));

    std::array<VkDescriptorSetLayoutBinding, pictures> bindings{};
    for (std::uint32_t i = 0; i < pictures; ++i) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = pictures;
    layout_info.pBindings = bindings.data();
    NF_RETURN_IF_ERROR(check(
        vk.vkCreateDescriptorSetLayout(device.handle(), &layout_info, nullptr, &store->layout_),
        "vkCreateDescriptorSetLayout"));

    const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                         max_materials * pictures};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool_info.maxSets = max_materials;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device.handle(), &pool_info, nullptr, &store->pool_),
              "vkCreateDescriptorPool"));

    const auto white = textures.add({1, 1, {255, 255, 255, 255}}, {});
    if (!white) {
        return white.error();
    }
    store->white_ = white.value();
    const auto plain = store->add(MaterialTextures{});
    if (!plain) {
        return plain.error();
    }
    store->plain_ = plain.value();
    return store;
}

MaterialStore::~MaterialStore() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), layout_, nullptr);
}

Result<MaterialHandle> MaterialStore::add(const MaterialTextures& textures) {
    GpuMaterial material;
    material.textures = {textures.colour, textures.metallic_roughness, textures.normal,
                         textures.occlusion, textures.emission};
    material.has_normal_map = textures.normal != TextureHandle{};
    return insert(std::move(material));
}

Result<MaterialHandle> MaterialStore::add(const ProgrammedMaterial& from) {
    GpuMaterial material;
    material.shader = from.shader;
    material.program = shaders_.find(from.shader);
    if (material.program == nullptr) {
        return make_error(ErrorCode::NotFound, "The material uses a shader that does not exist");
    }
    if (from.pictures.size() > pictures || from.values.size() > max_material_values) {
        return make_error(ErrorCode::InvalidArgument,
                          "A material can have {} pictures and {} numbers at most", pictures,
                          max_material_values);
    }
    std::ranges::copy(from.pictures, material.textures.begin());
    material.values.assign(from.values.begin(), from.values.end());
    return insert(std::move(material));
}

Status MaterialStore::set_values(MaterialHandle handle, std::span<const Vec4> values) {
    GpuMaterial* material = materials_.find(handle);
    if (material == nullptr || material->program == nullptr) {
        return make_error(ErrorCode::NotFound, "The material does not exist or has no numbers");
    }
    if (values.size() != material->values.size()) {
        return make_error(ErrorCode::InvalidArgument, "The material has {} numbers, not {}",
                          material->values.size(), values.size());
    }
    std::ranges::copy(values, material->values.begin());
    return {};
}

Result<MaterialHandle> MaterialStore::insert(GpuMaterial material) {
    std::array<VkDescriptorImageInfo, pictures> images{};
    for (std::size_t i = 0; i < pictures; ++i) {
        const TextureHandle handle = material.textures[i];
        const GpuTexture* texture = textures_.find(handle == TextureHandle{} ? white_ : handle);
        if (texture == nullptr) {
            return make_error(ErrorCode::NotFound,
                              "The material uses a texture that does not exist");
        }
        images[i] = {texture->sampler, texture->colour.view(), use::sampling.layout};
    }

    const VolkDeviceTable& vk = device_.vk();
    VkDescriptorSetAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    info.descriptorPool = pool_;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout_;
    NF_RETURN_IF_ERROR(
        check(vk.vkAllocateDescriptorSets(device_.handle(), &info, &material.descriptor),
              "vkAllocateDescriptorSets"));
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = material.descriptor;
    // Goes on to the next bindings, since they are all of the same kind.
    write.descriptorCount = pictures;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = images.data();
    vk.vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);

    for (const TextureHandle handle : material.textures) {
        if (GpuTexture* texture = textures_.find(handle)) {
            ++texture->users;
        }
    }
    if (material.program != nullptr) {
        ++material.program->users;
    }
    return materials_.insert(std::move(material));
}

Status MaterialStore::remove(MaterialHandle handle, std::uint64_t last_submitted_frame) {
    const auto material = materials_.remove(handle);
    if (!material) {
        return make_error(ErrorCode::NotFound,
                          "The material does not exist or was already destroyed");
    }
    for (const TextureHandle used : material->textures) {
        if (GpuTexture* texture = textures_.find(used)) {
            --texture->users;
        }
    }
    if (material->program != nullptr) {
        --material->program->users;
    }
    retired_.push_back({material->descriptor, last_submitted_frame});
    return {};
}

void MaterialStore::collect(std::uint64_t last_finished_frame) {
    std::erase_if(retired_, [&](const Retired& retired) {
        if (retired.last_frame > last_finished_frame) {
            return false;
        }
        // Cannot fail, according to the Vulkan specification.
        (void)device_.vk().vkFreeDescriptorSets(device_.handle(), pool_, 1, &retired.descriptor);
        return true;
    });
}

} // namespace nf::ray::vulkan
