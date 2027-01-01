// SPDX-License-Identifier: Apache-2.0
#include "vulkan/skin_pass.hpp"

#include "shaders/skin_comp.hpp"
#include "vulkan/shader_module.hpp"

#include <algorithm>

namespace nf::ray::vulkan {
namespace {

constexpr std::uint32_t group_size = 64;

struct Constants {
    std::uint32_t vertex_count;
    std::uint32_t first_bone;
    std::uint32_t bone_count;
    std::int32_t shown_bone;
};

Result<VkDescriptorSetLayout> layout_of(const Device& device, std::uint32_t buffers) {
    std::vector<VkDescriptorSetLayoutBinding> bindings(buffers);
    for (std::uint32_t i = 0; i < buffers; ++i) {
        bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
                       nullptr};
    }
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = buffers;
    info.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(
        check(device.vk().vkCreateDescriptorSetLayout(device.handle(), &info, nullptr, &layout),
              "vkCreateDescriptorSetLayout"));
    return layout;
}

Result<VkDescriptorPool> pool_for(const Device& device, std::uint32_t sets, std::uint32_t buffers) {
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, buffers};
    VkDescriptorPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = sets;
    info.poolSizeCount = 1;
    info.pPoolSizes = &size;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(
        check(device.vk().vkCreateDescriptorPool(device.handle(), &info, nullptr, &pool),
              "vkCreateDescriptorPool"));
    return pool;
}

Status allocate(const Device& device, VkDescriptorPool pool, VkDescriptorSetLayout layout,
                VkDescriptorSet& set) {
    VkDescriptorSetAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    info.descriptorPool = pool;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout;
    return check(device.vk().vkAllocateDescriptorSets(device.handle(), &info, &set),
                 "vkAllocateDescriptorSets");
}

void point_to(const Device& device, VkDescriptorSet set, std::uint32_t binding, VkBuffer buffer) {
    const VkDescriptorBufferInfo info{buffer, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &info;
    device.vk().vkUpdateDescriptorSets(device.handle(), 1, &write, 0, nullptr);
}

} // namespace

Result<std::unique_ptr<SkinPass>> SkinPass::create(const Device& device) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<SkinPass> result(new SkinPass(device));
    const auto mesh = layout_of(device, 3);
    if (!mesh) {
        return mesh.error();
    }
    result->mesh_layout_ = mesh.value();
    const auto bones = layout_of(device, 1);
    if (!bones) {
        return bones.error();
    }
    result->bones_layout_ = bones.value();
    constexpr auto count = static_cast<std::uint32_t>(frames_in_flight);
    const auto pool = pool_for(device, count, count);
    if (!pool) {
        return pool.error();
    }
    result->pool_ = pool.value();
    for (PerFrame& frame : result->frames_) {
        NF_RETURN_IF_ERROR(allocate(device, result->pool_, result->bones_layout_, frame.set));
    }

    const std::array layouts{result->mesh_layout_, result->bones_layout_};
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
    NF_RETURN_IF_ERROR(shader.load(skin_comp));
    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage = shader.stage(VK_SHADER_STAGE_COMPUTE_BIT);
    info.layout = result->layout_;
    NF_RETURN_IF_ERROR(check(vk.vkCreateComputePipelines(device.handle(), VK_NULL_HANDLE, 1, &info,
                                                         nullptr, &result->pipeline_),
                             "vkCreateComputePipelines"));
    return result;
}

SkinPass::~SkinPass() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyPipeline(device_.handle(), pipeline_, nullptr);
    vk.vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vk.vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), bones_layout_, nullptr);
    vk.vkDestroyDescriptorSetLayout(device_.handle(), mesh_layout_, nullptr);
}

Result<SkinWeights> SkinPass::connect(const Buffer& rest, const Buffer& bent,
                                      Buffer weights) const {
    // A pool of its own, so that it can go away at any time.
    const auto pool = pool_for(device_, 1, 3);
    if (!pool) {
        return pool.error();
    }
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (const Status made = allocate(device_, pool.value(), mesh_layout_, set); !made) {
        device_.vk().vkDestroyDescriptorPool(device_.handle(), pool.value(), nullptr);
        return made.error();
    }
    point_to(device_, set, 0, rest.handle());
    point_to(device_, set, 1, bent.handle());
    point_to(device_, set, 2, weights.handle());
    return SkinWeights(device_, std::move(weights), pool.value(), set);
}

Status SkinPass::upload(std::size_t frame, std::span<const Job> jobs) {
    std::vector<Mat4> all;
    for (const Job& job : jobs) {
        all.insert(all.end(), job.skin->bones.begin(), job.skin->bones.end());
    }
    if (jobs.empty()) {
        return {};
    }
    PerFrame& target = frames_.at(frame);
    const VkDeviceSize size = std::max<std::size_t>(all.size(), 64) * sizeof(Mat4);
    if (!target.bones || target.bones->size() < size) {
        auto created = Buffer::create(device_, size + size / 2, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                      BufferMemory::Upload);
        if (!created) {
            return created.error();
        }
        target.bones.reset();
        target.bones.emplace(std::move(created).value());
        point_to(device_, target.set, 0, target.bones->handle());
    }
    return all.empty() ? Status() : target.bones->write(all.data(), 0, all.size() * sizeof(Mat4));
}

void SkinPass::record(VkCommandBuffer commands, std::size_t frame,
                      std::span<const Job> jobs) const {
    if (jobs.empty()) {
        return;
    }
    const VolkDeviceTable& vk = device_.vk();
    const auto barrier = [&](VkPipelineStageFlags2 from, VkAccessFlags2 written,
                             VkPipelineStageFlags2 to, VkAccessFlags2 used) {
        VkMemoryBarrier2 memory{};
        memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        memory.srcStageMask = from;
        memory.srcAccessMask = written;
        memory.dstStageMask = to;
        memory.dstAccessMask = used;
        VkDependencyInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        info.memoryBarrierCount = 1;
        info.pMemoryBarriers = &memory;
        vk.vkCmdPipelineBarrier2(commands, &info);
    };
    constexpr VkPipelineStageFlags2 compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkPipelineStageFlags2 drawing = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
    // The frame before this one may still be drawing with the old vertices.
    barrier(drawing | compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, compute,
            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    vk.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    std::uint32_t first = 0;
    for (const Job& job : jobs) {
        const std::array sets{job.skin->weights.set(), frames_.at(frame).set};
        vk.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0,
                                   static_cast<std::uint32_t>(sets.size()), sets.data(), 0,
                                   nullptr);
        const auto count = static_cast<std::uint32_t>(job.skin->bones.size());
        const Constants constants{
            job.skin->vertex_count, first, count,
            job.skin->shown_bone ? static_cast<std::int32_t>(*job.skin->shown_bone) : -1};
        vk.vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants),
                              &constants);
        vk.vkCmdDispatch(commands, (job.skin->vertex_count + group_size - 1) / group_size, 1, 1);
        first += count;
    }
    barrier(compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, drawing,
            VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT);
}

} // namespace nf::ray::vulkan
