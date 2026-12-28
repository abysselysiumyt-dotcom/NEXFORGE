// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/geometry/mesh_data.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/allocator.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace nf::ray::vulkan {

struct GpuMesh {
    Buffer vertices;
    Buffer indices;
    std::uint32_t index_count = 0;
};

/// Owns all meshes on the GPU.
///
/// Frames are numbered from 1 in the order they are submitted. A destroyed mesh is
/// kept until the last frame that may use it has finished.
class MeshStore {
  public:
    [[nodiscard]] static Result<std::unique_ptr<MeshStore>> create(const Device& device);

    MeshStore(const MeshStore&) = delete;
    MeshStore& operator=(const MeshStore&) = delete;
    /// The GPU must be idle.
    ~MeshStore();

    /// Uploads a mesh and waits until that is done.
    [[nodiscard]] Result<MeshHandle> add(const geometry::MeshData& data);
    [[nodiscard]] const GpuMesh* find(MeshHandle handle) const { return meshes_.find(handle); }
    [[nodiscard]] Status remove(MeshHandle handle, std::uint64_t last_submitted_frame);
    /// Frees removed meshes that no unfinished frame uses.
    void collect(std::uint64_t last_finished_frame);

    [[nodiscard]] std::size_t size() const { return meshes_.size(); }

  private:
    struct Retired {
        GpuMesh mesh;
        std::uint64_t last_frame;
    };

    explicit MeshStore(const Device& device) : device_(device) {}
    [[nodiscard]] Status copy(const Buffer& staging, const GpuMesh& mesh) const;

    const Device& device_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer commands_ = VK_NULL_HANDLE;
    VkFence copied_ = VK_NULL_HANDLE;
    HandlePool<GpuMesh, MeshTag> meshes_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
