// SPDX-License-Identifier: Apache-2.0
#include "vulkan/texture_store.hpp"

#include "vulkan/image_use.hpp"

namespace nf::ray::vulkan {
namespace {

/// Plenty for an interface. Materials will need a different scheme anyway.
constexpr std::uint32_t max_textures = 1024;

} // namespace

Result<std::unique_ptr<TextureStore>> TextureStore::create(const Device& device,
                                                           const Uploader& uploader) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<TextureStore> store(new TextureStore(device, uploader));

    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateSampler(device.handle(), &sampler_info, nullptr, &store->sampler_),
              "vkCreateSampler"));

    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    NF_RETURN_IF_ERROR(check(
        vk.vkCreateDescriptorSetLayout(device.handle(), &layout_info, nullptr, &store->layout_),
        "vkCreateDescriptorSetLayout"));

    const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, max_textures};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool_info.maxSets = max_textures;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device.handle(), &pool_info, nullptr, &store->pool_),
              "vkCreateDescriptorPool"));
    return store;
}

TextureStore::~TextureStore() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), layout_, nullptr);
    vk.vkDestroySampler(device_.handle(), sampler_, nullptr);
}

Status TextureStore::check_size(std::uint32_t width, std::uint32_t height) const {
    const std::uint32_t max_size = device_.gpu().max_image_size;
    if (width == 0 || height == 0 || width > max_size || height > max_size) {
        return make_error(ErrorCode::InvalidArgument,
                          "Cannot create a {}x{} texture: sizes must be from 1 to {}", width,
                          height, max_size);
    }
    return {};
}

Result<TextureHandle> TextureStore::add(const Image& image) {
    NF_RETURN_IF_ERROR(check_size(image.width, image.height));
    const VkDeviceSize bytes = VkDeviceSize{image.width} * image.height * 4;
    if (image.pixels.size() != bytes) {
        return make_error(ErrorCode::InvalidArgument,
                          "A {}x{} image needs {} bytes of pixels but has {}", image.width,
                          image.height, bytes, image.pixels.size());
    }
    const auto staging =
        Buffer::create(device_, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferMemory::Upload);
    if (!staging) {
        return staging.error();
    }
    NF_RETURN_IF_ERROR(staging.value().write(image.pixels.data(), 0, bytes));

    auto colour = GpuImage::create(device_, {image.width, image.height}, texture_format,
                                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT);
    if (!colour) {
        return colour.error();
    }
    const VkImage target = colour.value().handle();
    NF_RETURN_IF_ERROR(uploader_.run([&](VkCommandBuffer commands) {
        const VolkDeviceTable& vk = device_.vk();
        transition(vk, commands, target, use::nothing, use::transfer_target);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {image.width, image.height, 1};
        vk.vkCmdCopyBufferToImage(commands, staging.value().handle(), target,
                                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        transition(vk, commands, target, use::transfer_target, use::sampling);
    }));
    return insert({std::move(colour).value(), std::nullopt, VK_NULL_HANDLE});
}

Result<TextureHandle> TextureStore::add_render_target(VkExtent2D extent) {
    NF_RETURN_IF_ERROR(check_size(extent.width, extent.height));
    auto colour = GpuImage::create(device_, extent, texture_format,
                                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT);
    if (!colour) {
        return colour.error();
    }
    auto depth =
        GpuImage::create(device_, extent, depth_format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                         VK_IMAGE_ASPECT_DEPTH_BIT);
    if (!depth) {
        return depth.error();
    }
    // It can be shown before anything was drawn into it.
    const VkImage target = colour.value().handle();
    NF_RETURN_IF_ERROR(uploader_.run([&](VkCommandBuffer commands) {
        const VolkDeviceTable& vk = device_.vk();
        transition(vk, commands, target, use::nothing, use::transfer_target);
        const VkClearColorValue black{{0.0F, 0.0F, 0.0F, 1.0F}};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vk.vkCmdClearColorImage(commands, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1,
                                &range);
        transition(vk, commands, target, use::transfer_target, use::sampling);
    }));
    return insert({std::move(colour).value(), std::move(depth).value(), VK_NULL_HANDLE});
}

Result<TextureHandle> TextureStore::insert(GpuTexture texture) {
    const VolkDeviceTable& vk = device_.vk();
    VkDescriptorSetAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    info.descriptorPool = pool_;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout_;
    NF_RETURN_IF_ERROR(
        check(vk.vkAllocateDescriptorSets(device_.handle(), &info, &texture.descriptor),
              "vkAllocateDescriptorSets"));

    const VkDescriptorImageInfo image{sampler_, texture.colour.view(), use::sampling.layout};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = texture.descriptor;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vk.vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
    return textures_.insert(std::move(texture));
}

Status TextureStore::remove(TextureHandle handle, std::uint64_t last_submitted_frame) {
    auto texture = textures_.remove(handle);
    if (!texture) {
        return make_error(ErrorCode::NotFound,
                          "The texture does not exist or was already destroyed");
    }
    retired_.push_back({std::move(*texture), last_submitted_frame});
    return {};
}

void TextureStore::collect(std::uint64_t last_finished_frame) {
    std::erase_if(retired_, [&](const Retired& retired) {
        if (retired.last_frame > last_finished_frame) {
            return false;
        }
        // Cannot fail, according to the Vulkan specification.
        (void)device_.vk().vkFreeDescriptorSets(device_.handle(), pool_, 1,
                                                &retired.texture.descriptor);
        return true;
    });
}

} // namespace nf::ray::vulkan
