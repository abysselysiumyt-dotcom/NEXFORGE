// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/material_store.hpp"
#include "vulkan/mesh_store.hpp"
#include "vulkan/scene_buffers.hpp"

#include <memory>
#include <span>

namespace nf::ray::vulkan {

/// A DrawItem whose parts have been looked up.
struct ResolvedDraw {
    const GpuMesh* mesh = nullptr;
    const GpuMaterial* material = nullptr;
    const DrawItem* item = nullptr;
};

/// Draws opaque meshes with depth testing, materials and lights.
class MeshPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<MeshPass>> create(const Device& device,
                                                                  const SceneBuffers& scene,
                                                                  const MaterialStore& materials,
                                                                  VkFormat colour_format);

    MeshPass(const MeshPass&) = delete;
    MeshPass& operator=(const MeshPass&) = delete;
    /// The GPU must be idle.
    ~MeshPass();

    /// The format of the images this pass can draw to.
    [[nodiscard]] VkFormat colour_format() const { return colour_format_; }

    /// Call between vkCmdBeginRendering and vkCmdEndRendering, with a depth
    /// attachment that was cleared to 0. `scene` holds the uploaded data, in which the view
    /// is number `view` and the draws begin at object `first_object`.
    void record(VkCommandBuffer commands, VkExtent2D extent, VkDescriptorSet scene,
                std::uint32_t view, std::uint32_t first_object,
                std::span<const ResolvedDraw> draws) const;

  private:
    MeshPass(const Device& device, VkFormat colour_format)
        : device_(device), colour_format_(colour_format) {}

    const Device& device_;
    VkFormat colour_format_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
