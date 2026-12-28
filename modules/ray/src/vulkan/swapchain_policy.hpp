// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "vulkan/vulkan_common.hpp"

#include <span>

// Decisions about how to configure a swapchain. These are pure functions so
// that they can be tested against drivers nobody on the project owns.
namespace nf::ray::vulkan {

/// Prefers an 8-bit sRGB format, which makes the GPU encode linear light for
/// the display. `formats` must not be empty.
[[nodiscard]] VkSurfaceFormatKHR choose_surface_format(std::span<const VkSurfaceFormatKHR> formats);

/// With vsync: FIFO, which every driver has. Without: mailbox, then immediate,
/// then FIFO.
[[nodiscard]] VkPresentModeKHR choose_present_mode(std::span<const VkPresentModeKHR> modes,
                                                   bool vsync);

/// The size the surface dictates, or else the requested size within its limits.
[[nodiscard]] VkExtent2D choose_extent(const VkSurfaceCapabilitiesKHR& capabilities,
                                       Extent requested);

/// One more than the minimum, so the driver does not make us wait for an image.
[[nodiscard]] std::uint32_t choose_image_count(const VkSurfaceCapabilitiesKHR& capabilities);

} // namespace nf::ray::vulkan
