// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_simulation.hpp"

#include "shaders/particles_comp.hpp"
#include "vulkan/shader_module.hpp"

#include <algorithm>

namespace nf::ray::vulkan {
namespace {

constexpr std::uint32_t group_size = 64;
/// view, emitter, trail. As in particle.glsl.
using Constants = std::array<std::uint32_t, 3>;

} // namespace

Result<std::unique_ptr<ParticleSimulation>> ParticleSimulation::create(const Device& device,
                                                                       const SceneBuffers& scene) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<ParticleSimulation> result(new ParticleSimulation(device));
    const VkDescriptorSetLayoutBinding binding{
        0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
        VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 1;
    set_info.pBindings = &binding;
    NF_RETURN_IF_ERROR(check(vk.vkCreateDescriptorSetLayout(device.handle(), &set_info, nullptr,
                                                            &result->points_layout_),
                             "vkCreateDescriptorSetLayout"));
    constexpr auto count = static_cast<std::uint32_t>(frames_in_flight);
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = count;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &size;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateDescriptorPool(device.handle(), &pool_info, nullptr, &result->pool_),
              "vkCreateDescriptorPool"));
    for (PerFrame& frame : result->frames_) {
        VkDescriptorSetAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        info.descriptorPool = result->pool_;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &result->points_layout_;
        NF_RETURN_IF_ERROR(check(vk.vkAllocateDescriptorSets(device.handle(), &info, &frame.set),
                                 "vkAllocateDescriptorSets"));
    }
    for (std::size_t i = 0; i < frames_in_flight; ++i) {
        NF_RETURN_IF_ERROR(result->prepare(i, 64)); // A descriptor may not be empty.
    }

    const std::array layouts{scene.descriptor_layout(), result->points_layout_};
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Constants)};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = static_cast<std::uint32_t>(layouts.size());
    layout_info.pSetLayouts = layouts.data();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &range;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreatePipelineLayout(device.handle(), &layout_info, nullptr, &result->layout_),
              "vkCreatePipelineLayout"));
    ShaderModule shader(device);
    NF_RETURN_IF_ERROR(shader.load(particles_comp));
    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage = shader.stage(VK_SHADER_STAGE_COMPUTE_BIT);
    info.layout = result->layout_;
    NF_RETURN_IF_ERROR(check(vk.vkCreateComputePipelines(device.handle(), VK_NULL_HANDLE, 1, &info,
                                                         nullptr, &result->pipeline_),
                             "vkCreateComputePipelines"));
    return result;
}

ParticleSimulation::~ParticleSimulation() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), points_layout_, nullptr);
}

std::uint32_t ParticleSimulation::most_points() const {
    // More would be half a gigabyte, for particles that nobody can tell apart.
    constexpr VkDeviceSize enough = 32'000'000;
    return static_cast<std::uint32_t>(
        std::min(device_.gpu().max_storage_buffer / sizeof(Vec4), enough));
}

Status ParticleSimulation::prepare(std::size_t frame, std::uint32_t points) {
    PerFrame& target = frames_.at(frame);
    const VkDeviceSize size = VkDeviceSize{points} * sizeof(Vec4);
    if (size == 0 || (target.points && target.points->size() >= size)) {
        return {};
    }
    const VkDeviceSize most = VkDeviceSize{most_points()} * sizeof(Vec4);
    auto created = Buffer::create(device_, std::max(std::min(size + size / 2, most), size),
                                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferMemory::Gpu);
    if (!created) {
        return created.error();
    }
    target.points.reset();
    target.points.emplace(std::move(created).value());
    const VkDescriptorBufferInfo info{target.points->handle(), 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = target.set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &info;
    device_.vk().vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
    return {};
}

void ParticleSimulation::record(VkCommandBuffer commands, std::size_t frame, VkDescriptorSet scene,
                                std::span<const EmitterData> emitters) const {
    const VolkDeviceTable& vk = device_.vk();
    const std::array sets{scene, frames_.at(frame).set};
    // An earlier picture has read the same buffer.
    VkMemoryBarrier2 before{};
    before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    before.srcStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    before.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    VkDependencyInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    wait.memoryBarrierCount = 1;
    wait.pMemoryBarriers = &before;
    vk.vkCmdPipelineBarrier2(commands, &wait);
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0,
                               static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    for (std::uint32_t i = 0; i < emitters.size(); ++i) {
        const std::uint32_t count = emitters[i].sizes[2];
        if (count == 0) {
            continue;
        }
        const Constants constants{0, i, 0};
        vk.vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants),
                              constants.data());
        vk.vkCmdDispatch(commands, (count + group_size - 1) / group_size, 1, 1);
    }
    VkMemoryBarrier2 memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    memory.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    memory.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    // Nearly all graphics begin with vertices anyway. This also covers the memory of a buffer that
    // was replaced by a larger one, if something else gets it.
    memory.dstStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
    memory.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &memory;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

} // namespace nf::ray::vulkan
