// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/device.hpp"

#include <memory>
#include <vector>

namespace nf::ray::vulkan {

/// Owns a VkSurfaceKHR.
class Surface {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Surface>>
    create(const Instance &instance, const platform::VulkanSurfaceProvider &provider);

    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
    ~Surface();

    [[nodiscard]] VkSurfaceKHR handle() const { return handle_; }

  private:
    explicit Surface(const Instance &instance) : instance_(instance) {}
    const Instance &instance_;
    VkSurfaceKHR handle_ = VK_NULL_HANDLE;
};

struct SwapchainImage {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    /// Signalled when drawing ends; presenting waits for it. It belongs to the
    /// image rather than to the frame because only acquiring the same image
    /// again proves that the presentation engine is done with it.
    VkSemaphore render_finished = VK_NULL_HANDLE;
};

/// Owns a swapchain. It never changes: resizing creates a new one.
class Swapchain {
  public:
    /// Returns null when the surface currently has no area. `previous` lets the
    /// driver reuse resources, and must be destroyed afterwards by its owner.
    [[nodiscard]] static Result<std::unique_ptr<Swapchain>> create(const Device &device,
                                                                   VkSurfaceKHR surface,
                                                                   Extent requested, bool vsync,
                                                                   const Swapchain *previous);

    Swapchain(const Swapchain &) = delete;
    Swapchain &operator=(const Swapchain &) = delete;
    /// The GPU must be idle.
    ~Swapchain();

    [[nodiscard]] VkSwapchainKHR handle() const { return handle_; }
    [[nodiscard]] VkFormat format() const { return format_; }
    [[nodiscard]] VkExtent2D extent() const { return extent_; }
    [[nodiscard]] const SwapchainImage &image(std::uint32_t index) const { return images_[index]; }
    /// Whether pixels can be copied out of the images.
    [[nodiscard]] bool can_capture() const { return can_capture_; }

  private:
    explicit Swapchain(const Device &device) : device_(device) {}

    const Device &device_;
    VkSwapchainKHR handle_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{};
    bool can_capture_ = false;
    std::vector<SwapchainImage> images_;
};

} // namespace nf::ray::vulkan
