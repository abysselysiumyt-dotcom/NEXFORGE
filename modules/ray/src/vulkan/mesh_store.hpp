// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/geometry/mesh_data.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/skin_pass.hpp"
#include "vulkan/uploader.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace nf::ray::vulkan {

struct GpuMesh {
    Buffer vertices; ///< As they are drawn. SkinPass writes them if there is a skin.
    Buffer indices;
    std::uint32_t index_count = 0;
    Vec3 centre; ///< Of a ball around it.
    float radius = 0.0F;
    std::optional<Skin> skin = {};
};

/// Owns all meshes on the GPU.
///
/// Frames are numbered from 1 in the order they are submitted. A destroyed mesh is
/// kept until the last frame that may use it has finished.
class MeshStore {
  public:
    MeshStore(const Device& device, const Uploader& uploader, const SkinPass& skins)
        : device_(device), uploader_(uploader), skins_(skins) {}

    MeshStore(const MeshStore&) = delete;
    MeshStore& operator=(const MeshStore&) = delete;
    /// The GPU must be idle.
    ~MeshStore() = default;

    /// Uploads a mesh and waits until that is done. With weights, bones can bend it.
    [[nodiscard]] Result<MeshHandle> add(const geometry::MeshData& data,
                                         std::span<const geometry::PointWeights> weights = {});
    [[nodiscard]] const GpuMesh* find(MeshHandle handle) const { return meshes_.find(handle); }
    [[nodiscard]] Status remove(MeshHandle handle, std::uint64_t last_submitted_frame);
    /// Frees removed meshes that no unfinished frame uses.
    void collect(std::uint64_t last_finished_frame);

    [[nodiscard]] Status set_weights(MeshHandle handle,
                                     std::span<const geometry::PointWeights> weights,
                                     std::uint64_t last_submitted_frame);
    [[nodiscard]] Status set_pose(MeshHandle handle, std::span<const Mat4> bones,
                                  std::optional<std::uint32_t> shown_bone);
    /// The meshes that have to be bent before the next frame is drawn.
    [[nodiscard]] std::vector<SkinPass::Job> jobs() const;
    /// They were.
    void forget_jobs() { posed_.clear(); }

    [[nodiscard]] std::size_t size() const { return meshes_.size(); }

  private:
    struct Retired {
        std::optional<GpuMesh> mesh;
        std::optional<SkinWeights> weights;
        std::uint64_t last_frame;
    };
    struct Copy {
        const void* data;
        VkDeviceSize size;
        const Buffer* to;
    };
    /// Copies to the GPU and waits for it.
    [[nodiscard]] Status copy(std::span<const Copy> copies) const;
    [[nodiscard]] Result<Buffer>
    make_weights(std::span<const geometry::PointWeights> weights) const;
    void pose_again(MeshHandle handle);

    const Device& device_;
    const Uploader& uploader_;
    const SkinPass& skins_;
    HandlePool<GpuMesh, MeshTag> meshes_;
    std::vector<Retired> retired_;
    std::vector<MeshHandle> posed_;
};

} // namespace nf::ray::vulkan
