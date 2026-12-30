// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "vulkan/device.hpp"

#include <memory>

namespace nf::ray::vulkan {

/// Draws a ground grid over the meshes of a view.
class GridPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<GridPass>>
    create(const Device& device, VkFormat colour_format, VkSampleCountFlagBits samples);

    GridPass(const GridPass&) = delete;
    GridPass& operator=(const GridPass&) = delete;
    /// The GPU must be idle.
    ~GridPass();

    /// Uses the viewport and scissor that MeshPass::record() has set.
    void record(VkCommandBuffer commands, const Mat4& view_projection, Vec3 eye,
                float line_width) const;

  private:
    GridPass(const Device& device, VkFormat colour_format)
        : device_(device), colour_format_(colour_format) {}

    const Device& device_;
    VkFormat colour_format_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
