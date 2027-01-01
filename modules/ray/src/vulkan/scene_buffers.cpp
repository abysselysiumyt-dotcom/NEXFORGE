// SPDX-License-Identifier: Apache-2.0
#include "vulkan/scene_buffers.hpp"

#include <algorithm>

namespace nf::ray::vulkan {

Vec4 eye_from(const Mat4& m) {
    // The eye is the one point that has x, y and w all zero after the projection. That makes
    // three equations, one per row, which this solves with determinants. A parallel
    // projection has no such point, and the same formula then gives a direction.
    const auto row = [&m](std::size_t i) { return Vec3{m.at(i, 0), m.at(i, 1), m.at(i, 2)}; };
    const Vec3 a = row(0);
    const Vec3 b = row(1);
    const Vec3 c = row(3);
    const float w = dot(a, cross(b, c));
    const Vec3 point =
        -(m.at(0, 3) * cross(b, c) + m.at(1, 3) * cross(c, a) + m.at(3, 3) * cross(a, b));
    const float scale = length(a) * length(b) * length(c);
    if (std::abs(w) > 1e-6F * scale) {
        const Vec3 eye = point * (1.0F / w);
        return {eye.x, eye.y, eye.z, 1.0F};
    }
    Vec3 direction = cross(a, b);
    if (length(direction) == 0.0F) {
        return {0.0F, 0.0F, 1.0F, 0.0F}; // Not a camera at all.
    }
    // Nearer things have a larger depth.
    direction = normalise(direction) * (dot(direction, row(2)) < 0.0F ? -1.0F : 1.0F);
    return {direction.x, direction.y, direction.z, 0.0F};
}

Result<std::unique_ptr<SceneBuffers>> SceneBuffers::create(const Device& device) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<SceneBuffers> result(new SceneBuffers(device));

    std::array<VkDescriptorSetLayoutBinding, 9> bindings{};
    for (std::uint32_t i = 0; i < bindings.size(); ++i) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags =
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    layout_info.pBindings = bindings.data();
    NF_RETURN_IF_ERROR(check(
        vk.vkCreateDescriptorSetLayout(device.handle(), &layout_info, nullptr, &result->layout_),
        "vkCreateDescriptorSetLayout"));

    constexpr auto count = static_cast<std::uint32_t>(frames_in_flight);
    const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                         count * static_cast<std::uint32_t>(bindings.size())};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = count;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device.handle(), &pool_info, nullptr, &result->pool_),
              "vkCreateDescriptorPool"));
    for (PerFrame& frame : result->frames_) {
        VkDescriptorSetAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        info.descriptorPool = result->pool_;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &result->layout_;
        NF_RETURN_IF_ERROR(
            check(vk.vkAllocateDescriptorSets(device.handle(), &info, &frame.descriptor),
                  "vkAllocateDescriptorSets"));
    }
    return result;
}

SceneBuffers::~SceneBuffers() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), layout_, nullptr);
}

Status SceneBuffers::write(PerFrame& frame, std::uint32_t binding, const void* data,
                           VkDeviceSize size) {
    std::optional<Buffer>& buffer = frame.buffers[binding];
    if (!buffer || buffer->size() < size) {
        // Some extra, so that slowly growing scenes do not reallocate every frame. Never
        // empty, because the shaders need something to be there.
        const VkDeviceSize wanted = std::max<VkDeviceSize>(size + size / 2, 1024);
        const VkDeviceSize limit = device_.gpu().max_storage_buffer;
        if (size > limit) {
            return make_error(ErrorCode::InvalidArgument,
                              "This GPU cannot draw so many objects or lights at once");
        }
        auto created = Buffer::create(device_, std::min(wanted, limit),
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferMemory::Upload);
        if (!created) {
            return created.error();
        }
        buffer.reset();
        buffer.emplace(std::move(created).value());
        const VkDescriptorBufferInfo info{buffer->handle(), 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet descriptor{};
        descriptor.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptor.dstSet = frame.descriptor;
        descriptor.dstBinding = binding;
        descriptor.descriptorCount = 1;
        descriptor.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        descriptor.pBufferInfo = &info;
        device_.vk().vkUpdateDescriptorSets(device_.handle(), 1, &descriptor, 0, nullptr);
    }
    return size == 0 ? Status() : buffer->write(data, 0, size);
}

Status SceneBuffers::upload(std::size_t frame, std::span<const ViewData> views,
                            std::span<const ObjectData> objects, std::span<const LightData> lights,
                            std::span<const std::uint32_t> numbers,
                            std::span<const EmitterData> emitters, std::span<const Vec4> values,
                            std::span<const WaterData> waters, std::span<const Vec4> ripples,
                            std::span<const Vec4> particle_data) {
    PerFrame& target = frames_[frame];
    NF_RETURN_IF_ERROR(write(target, 0, views.data(), views.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 1, objects.data(), objects.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 2, lights.data(), lights.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 3, numbers.data(), numbers.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 4, emitters.data(), emitters.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 5, values.data(), values.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 6, waters.data(), waters.size_bytes()));
    NF_RETURN_IF_ERROR(write(target, 7, ripples.data(), ripples.size_bytes()));
    return write(target, 8, particle_data.data(), particle_data.size_bytes());
}

} // namespace nf::ray::vulkan
