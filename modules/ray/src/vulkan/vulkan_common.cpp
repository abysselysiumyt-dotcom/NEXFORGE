// SPDX-License-Identifier: Apache-2.0
#include "vulkan/image_use.hpp"

namespace nf::ray::vulkan {

std::string_view result_name(VkResult result) {
#define NF_CASE(name)                                                                              \
    case name:                                                                                     \
        return #name
    switch (result) {
        NF_CASE(VK_SUCCESS);
        NF_CASE(VK_NOT_READY);
        NF_CASE(VK_TIMEOUT);
        NF_CASE(VK_INCOMPLETE);
        NF_CASE(VK_ERROR_OUT_OF_HOST_MEMORY);
        NF_CASE(VK_ERROR_OUT_OF_DEVICE_MEMORY);
        NF_CASE(VK_ERROR_INITIALIZATION_FAILED);
        NF_CASE(VK_ERROR_DEVICE_LOST);
        NF_CASE(VK_ERROR_MEMORY_MAP_FAILED);
        NF_CASE(VK_ERROR_LAYER_NOT_PRESENT);
        NF_CASE(VK_ERROR_EXTENSION_NOT_PRESENT);
        NF_CASE(VK_ERROR_FEATURE_NOT_PRESENT);
        NF_CASE(VK_ERROR_INCOMPATIBLE_DRIVER);
        NF_CASE(VK_ERROR_TOO_MANY_OBJECTS);
        NF_CASE(VK_ERROR_FORMAT_NOT_SUPPORTED);
        NF_CASE(VK_ERROR_SURFACE_LOST_KHR);
        NF_CASE(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR);
        NF_CASE(VK_SUBOPTIMAL_KHR);
        NF_CASE(VK_ERROR_OUT_OF_DATE_KHR);
    default:
        return "unlisted VkResult";
    }
#undef NF_CASE
}

Status check(VkResult result, std::string_view call, std::source_location where) {
    if (result == VK_SUCCESS) {
        return {};
    }
    return Error{
        ErrorCode::Graphics,
        std::format("{} failed: {} ({})", call, result_name(result), static_cast<int>(result)),
        where};
}

namespace {

void record_barrier(const VolkDeviceTable& vk, VkCommandBuffer commands, VkImage image,
                    ImageUse from, ImageUse to, const VkImageSubresourceRange& range) {
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = from.stage;
    barrier.srcAccessMask = from.access;
    barrier.dstStageMask = to.stage;
    barrier.dstAccessMask = to.access;
    barrier.oldLayout = from.layout;
    barrier.newLayout = to.layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = range;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

} // namespace

void transition(const VolkDeviceTable& vk, VkCommandBuffer commands, VkImage image, ImageUse from,
                ImageUse to, VkImageAspectFlags aspect) {
    record_barrier(vk, commands, image, from, to, {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1});
}

void transition_level(const VolkDeviceTable& vk, VkCommandBuffer commands, VkImage image,
                      std::uint32_t level, ImageUse from, ImageUse to) {
    record_barrier(vk, commands, image, from, to, {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1});
}

} // namespace nf::ray::vulkan
