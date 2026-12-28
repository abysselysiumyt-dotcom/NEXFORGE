// SPDX-License-Identifier: Apache-2.0
#include "vulkan/swapchain.hpp"

#include "nexforge/core/log.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/swapchain_policy.hpp"

namespace nf::ray::vulkan {

Result<std::unique_ptr<Surface>> Surface::create(const Instance& instance,
                                                 const platform::VulkanSurfaceProvider& provider) {
    const auto handle = provider.create_surface(instance.handle());
    if (!handle) {
        return handle.error();
    }
    std::unique_ptr<Surface> surface(new Surface(instance));
    surface->handle_ = reinterpret_cast<VkSurfaceKHR>(handle.value());
    return surface;
}

Surface::~Surface() { instance_.vk().vkDestroySurfaceKHR(instance_.handle(), handle_, nullptr); }

Result<std::unique_ptr<Swapchain>> Swapchain::create(const Device& device, VkSurfaceKHR surface,
                                                     Extent requested, bool vsync,
                                                     const Swapchain* previous) {
    const VolkInstanceTable& instance_vk = device.instance().vk();
    const VolkDeviceTable& vk = device.vk();
    const VkPhysicalDevice gpu = device.gpu().handle;

    VkSurfaceCapabilitiesKHR capabilities{};
    NF_RETURN_IF_ERROR(
        check(instance_vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &capabilities),
              "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
    const VkExtent2D extent = choose_extent(capabilities, requested);
    if (extent.width == 0 || extent.height == 0) {
        return std::unique_ptr<Swapchain>();
    }

    const auto formats = enumerate<VkSurfaceFormatKHR>(
        "vkGetPhysicalDeviceSurfaceFormatsKHR",
        [&](std::uint32_t* count, VkSurfaceFormatKHR* data) {
            return instance_vk.vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, count, data);
        });
    if (!formats) {
        return formats.error();
    }
    const auto modes = enumerate<VkPresentModeKHR>(
        "vkGetPhysicalDeviceSurfacePresentModesKHR",
        [&](std::uint32_t* count, VkPresentModeKHR* data) {
            return instance_vk.vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface, count, data);
        });
    if (!modes) {
        return modes.error();
    }
    if (formats.value().empty()) {
        return make_error(ErrorCode::Unsupported, "This window supports no pixel formats");
    }
    const VkSurfaceFormatKHR format = choose_surface_format(formats.value());

    std::unique_ptr<Swapchain> swapchain(new Swapchain(device));
    swapchain->format_ = format.format;
    swapchain->extent_ = extent;
    swapchain->can_capture_ =
        (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;

    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface;
    info.minImageCount = choose_image_count(capabilities);
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (swapchain->can_capture_) {
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = capabilities.currentTransform;
    info.compositeAlpha =
        (capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0
            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
            : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = choose_present_mode(modes.value(), vsync);
    info.clipped = VK_TRUE;
    info.oldSwapchain = previous != nullptr ? previous->handle_ : VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateSwapchainKHR(device.handle(), &info, nullptr, &swapchain->handle_),
              "vkCreateSwapchainKHR"));

    const auto images =
        enumerate<VkImage>("vkGetSwapchainImagesKHR", [&](std::uint32_t* count, VkImage* data) {
            return vk.vkGetSwapchainImagesKHR(device.handle(), swapchain->handle_, count, data);
        });
    if (!images) {
        return images.error();
    }
    for (const VkImage image : images.value()) {
        // Added first and filled in after, so a failure here still cleans up.
        SwapchainImage& entry = swapchain->images_.emplace_back();
        entry.image = image;
        const auto view =
            create_image_view(device, image, format.format, VK_IMAGE_ASPECT_COLOR_BIT);
        if (!view) {
            return view.error();
        }
        entry.view = view.value();
        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        NF_RETURN_IF_ERROR(check(
            vk.vkCreateSemaphore(device.handle(), &semaphore_info, nullptr, &entry.render_finished),
            "vkCreateSemaphore"));
    }
    log::debug("ray", "Swapchain: {}x{}, {} images, format {}, present mode {}", extent.width,
               extent.height, swapchain->images_.size(), static_cast<int>(format.format),
               static_cast<int>(info.presentMode));
    return swapchain;
}

Swapchain::~Swapchain() {
    const VolkDeviceTable& vk = device_.vk();
    for (const SwapchainImage& image : images_) {
        vk.vkDestroySemaphore(device_.handle(), image.render_finished, nullptr);
        vk.vkDestroyImageView(device_.handle(), image.view, nullptr);
    }
    vk.vkDestroySwapchainKHR(device_.handle(), handle_, nullptr);
}

} // namespace nf::ray::vulkan
