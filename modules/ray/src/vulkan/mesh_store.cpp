// SPDX-License-Identifier: Apache-2.0
#include "vulkan/mesh_store.hpp"

#include <algorithm>

namespace nf::ray::vulkan {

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
                 static_cast<std::uint32_t>(data.indices.size()), Vec3{}, 0.0F};
    Vec3 low = data.vertices.front().position;
    Vec3 high = low;
    for (const geometry::Vertex& vertex : data.vertices) {
        const Vec3 p = vertex.position;
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    mesh.centre = (low + high) * 0.5F;
    mesh.radius = length(high - low) * 0.5F;
    NF_RETURN_IF_ERROR(uploader_.run([&](VkCommandBuffer commands) {
        const VolkDeviceTable& vk = device_.vk();
        const VkBuffer source = staging.value().handle();
        const VkBufferCopy vertex_region{0, 0, vertex_bytes};
        const VkBufferCopy index_region{vertex_bytes, 0, index_bytes};
        // The memory may have belonged to a mesh that was drawn a moment ago. That frame has
        // finished, but the validation layer only knows so if the order is also stated here.
        VkMemoryBarrier2 before{};
        before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        before.srcStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        before.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        VkDependencyInfo order{};
        order.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        order.memoryBarrierCount = 1;
        order.pMemoryBarriers = &before;
        vk.vkCmdPipelineBarrier2(commands, &order);
        vk.vkCmdCopyBuffer(commands, source, mesh.vertices.handle(), 1, &vertex_region);
        vk.vkCmdCopyBuffer(commands, source, mesh.indices.handle(), 1, &index_region);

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
        vk.vkCmdPipelineBarrier2(commands, &dependency);
    }));
    return meshes_.insert(std::move(mesh));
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
