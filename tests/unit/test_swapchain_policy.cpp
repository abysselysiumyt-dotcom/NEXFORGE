// SPDX-License-Identifier: Apache-2.0
#include "vulkan/swapchain_policy.hpp"

#include <doctest/doctest.h>

#include <limits>

using namespace nf::ray::vulkan;

TEST_CASE("An sRGB format is preferred, whatever the order") {
    const std::vector<VkSurfaceFormatKHR> formats{
        {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
        {VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_HDR10_ST2084_EXT},
        {VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
    };
    CHECK(choose_surface_format(formats).format == VK_FORMAT_R8G8B8A8_SRGB);
}

TEST_CASE("Without an sRGB format the first one is used") {
    const std::vector<VkSurfaceFormatKHR> formats{
        {VK_FORMAT_R5G6B5_UNORM_PACK16, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}};
    CHECK(choose_surface_format(formats).format == VK_FORMAT_R5G6B5_UNORM_PACK16);
}

TEST_CASE("Present mode follows the vsync setting") {
    const std::vector all{VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR,
                          VK_PRESENT_MODE_FIFO_KHR};
    const std::vector no_mailbox{VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR};
    const std::vector fifo_only{VK_PRESENT_MODE_FIFO_KHR};
    CHECK(choose_present_mode(all, true) == VK_PRESENT_MODE_FIFO_KHR);
    CHECK(choose_present_mode(all, false) == VK_PRESENT_MODE_MAILBOX_KHR);
    CHECK(choose_present_mode(no_mailbox, false) == VK_PRESENT_MODE_IMMEDIATE_KHR);
    CHECK(choose_present_mode(fifo_only, false) == VK_PRESENT_MODE_FIFO_KHR);
}

TEST_CASE("The surface's own size wins, otherwise the request is clamped") {
    VkSurfaceCapabilitiesKHR capabilities{};
    capabilities.currentExtent = {800, 600};
    CHECK(choose_extent(capabilities, {1, 1}).width == 800);

    constexpr auto undefined = std::numeric_limits<std::uint32_t>::max();
    capabilities.currentExtent = {undefined, undefined};
    capabilities.minImageExtent = {16, 16};
    capabilities.maxImageExtent = {4096, 2048};
    const VkExtent2D clamped = choose_extent(capabilities, {5000, 1});
    CHECK(clamped.width == 4096);
    CHECK(clamped.height == 16);
}

TEST_CASE("Image count is one above the minimum, within the maximum") {
    VkSurfaceCapabilitiesKHR capabilities{};
    capabilities.minImageCount = 2;
    capabilities.maxImageCount = 0; // No limit.
    CHECK(choose_image_count(capabilities) == 3);
    capabilities.maxImageCount = 2;
    CHECK(choose_image_count(capabilities) == 2);
}
