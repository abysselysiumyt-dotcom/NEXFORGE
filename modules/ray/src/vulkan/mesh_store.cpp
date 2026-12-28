// SPDX-License-Identifier: Apache-2.0
#include "vulkan/mesh_store.hpp"

#include <limits>

namespace nf::ray::vulkan {

Result<std::unique_ptr<MeshStore>> MeshStore::create(const Device& device) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<MeshStore> store(new MeshStore(device));

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = device.gpu().queue_family;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateCommandPool(device.handle(), &pool_info, nullptr, &store->pool_),
              "vkCreateCommandPool"));

    VkCommandBufferAllocateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    buffer_info.commandPool = store->pool_;
    buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    buffer_info.commandBufferCount = 1;
    NF_RETURN_IF_ERROR(
        check(vk.vkAllocateCommandBuffers(device.handle(), &buffer_info, &store->commands_),
              "vkAllocateCommandBuffers"));

    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    NF_RETURN_IF_ERROR(check(
        vk.vkCreateFence(device.handle(), &fence_info, nullptr, &store->copied_), "vkCreateFence"));
    return store;
}

MeshStore::~MeshStore() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyFence(device_.handle(), copied_, nullptr);
    vk.vkDestroyCommandPool(device_.handle(), pool_, nullptr);
}

Result<MeshHandle> MeshStore::add(const geometry::MeshData& data) {
    NF_RETURN_IF_ERROR(geometry::validate(data));
    const VkDeviceSize vertex_bytes = data.vertices.size() * sizeof(geometry::Vertex);
    const VkDeviceSize index_bytes = data.indices.size() * sizeof(std::uint32_t);

    const auto staging = Buffer::create(device_, vertex_bytes + index_bytes,
                                        VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferMemory::Upload);
    if (!staging) {
        return staging.error();
    }
    NF_RETURN_IF_ERROR(staging.value().write(data.vertices.data(), 0, vertex_bytes));
    NF_RETURN_IF_ERROR(staging.value().write(data.indices.data(), vertex_bytes, index_bytes));

    auto vertices = Buffer::create(
        device_, vertex_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        BufferMemory::Gpu);
    if (!vertices) {
        return vertices.error();
    }
    auto indices = Buffer::create(
        device_, index_bytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        BufferMemory::Gpu);
    if (!indices) {
        return indices.error();
    }
    GpuMesh mesh{std::move(vertices).value(), std::move(indices).value(),
                 static_cast<std::uint32_t>(data.indices.size())};
    NF_RETURN_IF_ERROR(copy(staging.value(), mesh));
    return meshes_.insert(std::move(mesh));
}

Status MeshStore::copy(const Buffer& staging, const GpuMesh& mesh) const {
    const VolkDeviceTable& vk = device_.vk();
    NF_RETURN_IF_ERROR(
        check(vk.vkResetCommandPool(device_.handle(), pool_, 0), "vkResetCommandPool"));
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    NF_RETURN_IF_ERROR(
        check(vk.vkBeginCommandBuffer(commands_, &begin_info), "vkBeginCommandBuffer"));

    const VkBufferCopy vertex_region{0, 0, mesh.vertices.size()};
    const VkBufferCopy index_region{mesh.vertices.size(), 0, mesh.indices.size()};
    vk.vkCmdCopyBuffer(commands_, staging.handle(), mesh.vertices.handle(), 1, &vertex_region);
    vk.vkCmdCopyBuffer(commands_, staging.handle(), mesh.indices.handle(), 1, &index_region);

    // Also covers later submissions, so drawing needs no barrier of its own.
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands_, &dependency);
    NF_RETURN_IF_ERROR(check(vk.vkEndCommandBuffer(commands_), "vkEndCommandBuffer"));

    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = commands_;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    NF_RETURN_IF_ERROR(
        check(vk.vkQueueSubmit2(device_.queue(), 1, &submit, copied_), "vkQueueSubmit2"));
    NF_RETURN_IF_ERROR(check(vk.vkWaitForFences(device_.handle(), 1, &copied_, VK_TRUE,
                                                std::numeric_limits<std::uint64_t>::max()),
                             "vkWaitForFences"));
    return check(vk.vkResetFences(device_.handle(), 1, &copied_), "vkResetFences");
}

Status MeshStore::remove(MeshHandle handle, std::uint64_t last_submitted_frame) {
    auto mesh = meshes_.remove(handle);
    if (!mesh) {
        return make_error(ErrorCode::NotFound, "The mesh does not exist or was already destroyed");
    }
    retired_.push_back({std::move(*mesh), last_submitted_frame});
    return {};
}

void MeshStore::collect(std::uint64_t last_finished_frame) {
    std::erase_if(retired_, [last_finished_frame](const Retired& retired) {
        return retired.last_frame <= last_finished_frame;
    });
}

} // namespace nf::ray::vulkan
