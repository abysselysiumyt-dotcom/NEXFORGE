// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/image.hpp"
#include "vulkan/device.hpp"

#include <memory>

namespace nf::ray::vulkan {

[[nodiscard]] Result<VkImageView> create_colour_view(const Device &device, VkImage image,
                                                     VkFormat format);

/// A colour image to draw into when there is no window.
class OffscreenTarget {
  public:
    static constexpr VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;

    [[nodiscard]] static Result<std::unique_ptr<OffscreenTarget>> create(const Device &device,
                                                                         VkExtent2D extent);

    OffscreenTarget(const OffscreenTarget &) = delete;
    OffscreenTarget &operator=(const OffscreenTarget &) = delete;
    /// The GPU must be idle.
    ~OffscreenTarget();

    [[nodiscard]] VkImage image() const { return image_; }
    [[nodiscard]] VkImageView view() const { return view_; }
    [[nodiscard]] VkExtent2D extent() const { return extent_; }

  private:
    explicit OffscreenTarget(const Device &device) : device_(device) {}

    const Device &device_;
    VkExtent2D extent_{};
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
};

/// CPU-visible memory that the GPU copies a finished frame into.
class ReadbackBuffer {
  public:
    /// Fails for formats other than 8-bit RGBA and BGRA.
    [[nodiscard]] static Result<std::unique_ptr<ReadbackBuffer>>
    create(const Device &device, VkExtent2D extent, VkFormat format);

    ReadbackBuffer(const ReadbackBuffer &) = delete;
    ReadbackBuffer &operator=(const ReadbackBuffer &) = delete;
    /// The GPU must have finished copying.
    ~ReadbackBuffer();

    /// Records the copy. The image must be in TRANSFER_SRC_OPTIMAL layout.
    void record_copy(VkCommandBuffer commands, VkImage image) const;

    /// Call after the copy has finished on the GPU.
    [[nodiscard]] Result<Image> read() const;

  private:
    explicit ReadbackBuffer(const Device &device) : device_(device) {}

    const Device &device_;
    VkExtent2D extent_{};
    bool swap_red_and_blue_ = false;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
