// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/vulkan_common.hpp"

namespace nf::ray::vulkan {

/// What an image is used for at one point in a frame.
struct ImageUse {
    VkImageLayout layout;
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 access;
};

namespace use {

inline constexpr ImageUse drawing{VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                  VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
/// Goes on with what is there already.
inline constexpr ImageUse redrawing{
    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT};
inline constexpr ImageUse sampling{VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
inline constexpr ImageUse copy_source{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
inline constexpr ImageUse transfer_target{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                          VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                          VK_ACCESS_2_TRANSFER_WRITE_BIT};
inline constexpr ImageUse transfer_source{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                          VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                          VK_ACCESS_2_TRANSFER_READ_BIT};
/// A new image, or one whose contents are not needed. Nothing uses it any more.
inline constexpr ImageUse nothing{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE,
                                  VK_ACCESS_2_NONE};

} // namespace use

/// Records a barrier for all mip levels: everything `from` finishes before anything in `to`
/// starts.
void transition(const VolkDeviceTable& vk, VkCommandBuffer commands, VkImage image, ImageUse from,
                ImageUse to, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);
/// The same for one mip level of a colour image.
void transition_level(const VolkDeviceTable& vk, VkCommandBuffer commands, VkImage image,
                      std::uint32_t level, ImageUse from, ImageUse to);

} // namespace nf::ray::vulkan
