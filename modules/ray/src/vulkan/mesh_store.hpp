// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/geometry/mesh_data.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/uploader.hpp"

#include <cstdint>
#include <vector>

namespace nf::ray::vulkan {

struct GpuMesh {
    Buffer vertices;
    Buffer indices;
    std::uint32_t index_count = 0;
    Vec3 centre; ///< Of a ball around it.
    float radius = 0.0F;
};

/// Owns all meshes on the GPU.
///
/// Frames are numbered from 1 in the order they are submitted. A destroyed mesh is
/// kept until the last frame that may use it has finished.
class MeshStore {
  public:
    MeshStore(const Device& device, const Uploader& uploader)
        : device_(device), uploader_(uploader) {}

    MeshStore(const MeshStore&) = delete;
    MeshStore& operator=(const MeshStore&) = delete;
    /// The GPU must be idle.
    ~MeshStore() = default;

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

    const Device& device_;
    const Uploader& uploader_;
    HandlePool<GpuMesh, MeshTag> meshes_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
