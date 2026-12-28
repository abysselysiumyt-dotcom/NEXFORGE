// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/image.hpp"
#include "vulkan/allocator.hpp"

namespace nf::ray::vulkan {

/// CPU-visible memory that the GPU copies a finished frame into. The GPU must have
/// finished copying before this is destroyed.
class ReadbackBuffer {
  public:
    /// Fails for formats other than 8-bit RGBA and BGRA.
    [[nodiscard]] static Result<ReadbackBuffer> create(const Device& device, VkExtent2D extent,
                                                       VkFormat format);

    /// Records the copy. The image must be in TRANSFER_SRC_OPTIMAL layout.
    void record_copy(VkCommandBuffer commands, VkImage image) const;

    /// Call after the copy has finished on the GPU.
    [[nodiscard]] Result<Image> read() const;

  private:
    ReadbackBuffer(const Device& device, Buffer buffer, VkExtent2D extent, bool swap_red_and_blue)
        : device_(&device), buffer_(std::move(buffer)), extent_(extent),
          swap_red_and_blue_(swap_red_and_blue) {}

    const Device* device_;
    Buffer buffer_;
    VkExtent2D extent_;
    bool swap_red_and_blue_;
};

} // namespace nf::ray::vulkan
