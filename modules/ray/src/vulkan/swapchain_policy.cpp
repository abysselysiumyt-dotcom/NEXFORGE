// SPDX-License-Identifier: Apache-2.0
#include "vulkan/swapchain_policy.hpp"

#include <algorithm>
#include <limits>

namespace nf::ray::vulkan {

VkSurfaceFormatKHR choose_surface_format(std::span<const VkSurfaceFormatKHR> formats) {
    NF_VERIFY(!formats.empty(), "a surface always has at least one format");
    for (const VkFormat wanted : {VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB}) {
        for (const VkSurfaceFormatKHR &format : formats) {
            if (format.format == wanted && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                return format;
            }
        }
    }
    return formats.front();
}

VkPresentModeKHR choose_present_mode(std::span<const VkPresentModeKHR> modes, bool vsync) {
    if (!vsync) {
        for (const VkPresentModeKHR wanted :
             {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
            if (std::ranges::find(modes, wanted) != modes.end()) {
                return wanted;
            }
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

VkExtent2D choose_extent(const VkSurfaceCapabilitiesKHR &capabilities, Extent requested) {
    // This special value means that the swapchain decides the window's size.
    if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
        return capabilities.currentExtent;
    }
    return {std::clamp(requested.width, capabilities.minImageExtent.width,
                       capabilities.maxImageExtent.width),
            std::clamp(requested.height, capabilities.minImageExtent.height,
                       capabilities.maxImageExtent.height)};
}

std::uint32_t choose_image_count(const VkSurfaceCapabilitiesKHR &capabilities) {
    const std::uint32_t wanted = capabilities.minImageCount + 1;
    // A maximum of zero means that there is no limit.
    return capabilities.maxImageCount == 0 ? wanted : std::min(wanted, capabilities.maxImageCount);
}

} // namespace nf::ray::vulkan
