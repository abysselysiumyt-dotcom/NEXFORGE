// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/device.hpp"

#include <memory>

namespace nf::ray::vulkan {

/// Draws the built-in triangle. It will be replaced by mesh rendering.
class TrianglePass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<TrianglePass>> create(const Device &device,
                                                                      VkFormat colour_format);

    TrianglePass(const TrianglePass &) = delete;
    TrianglePass &operator=(const TrianglePass &) = delete;
    /// The GPU must be idle.
    ~TrianglePass();

    /// The format of the images this pass can draw to.
    [[nodiscard]] VkFormat colour_format() const { return colour_format_; }

    /// Call between vkCmdBeginRendering and vkCmdEndRendering.
    void record(VkCommandBuffer commands, VkExtent2D extent) const;

  private:
    TrianglePass(const Device &device, VkFormat colour_format)
        : device_(device), colour_format_(colour_format) {}

    const Device &device_;
    VkFormat colour_format_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
