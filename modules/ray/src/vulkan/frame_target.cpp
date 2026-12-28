// SPDX-License-Identifier: Apache-2.0
#include "vulkan/frame_target.hpp"

#include <cstring>
#include <utility>

namespace nf::ray::vulkan {

Result<VkImageView> create_colour_view(const Device& device, VkImage image, VkFormat format) {
    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(check(device.vk().vkCreateImageView(device.handle(), &info, nullptr, &view),
                             "vkCreateImageView"));
    return view;
}

Result<std::unique_ptr<OffscreenTarget>> OffscreenTarget::create(const Device& device,
                                                                 VkExtent2D extent) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<OffscreenTarget> target(new OffscreenTarget(device));
    target->extent_ = extent;

    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {extent.width, extent.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateImage(device.handle(), &info, nullptr, &target->image_), "vkCreateImage"));

    VkMemoryRequirements requirements{};
    vk.vkGetImageMemoryRequirements(device.handle(), target->image_, &requirements);
    const auto memory = device.allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!memory) {
        return memory.error();
    }
    target->memory_ = memory.value();
    NF_RETURN_IF_ERROR(
        check(vk.vkBindImageMemory(device.handle(), target->image_, target->memory_, 0),
              "vkBindImageMemory"));

    const auto view = create_colour_view(device, target->image_, format);
    if (!view) {
        return view.error();
    }
    target->view_ = view.value();
    return target;
}

OffscreenTarget::~OffscreenTarget() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyImageView(device_.handle(), view_, nullptr);
    vk.vkDestroyImage(device_.handle(), image_, nullptr);
    vk.vkFreeMemory(device_.handle(), memory_, nullptr);
}

Result<std::unique_ptr<ReadbackBuffer>> ReadbackBuffer::create(const Device& device,
                                                               VkExtent2D extent, VkFormat format) {
    const bool rgba = format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_R8G8B8A8_UNORM;
    const bool bgra = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_B8G8R8A8_UNORM;
    if (!rgba && !bgra) {
        return make_error(ErrorCode::Unsupported, "Cannot capture images in VkFormat {}",
                          static_cast<int>(format));
    }

    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<ReadbackBuffer> readback(new ReadbackBuffer(device));
    readback->extent_ = extent;
    readback->swap_red_and_blue_ = bgra;

    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = VkDeviceSize{extent.width} * extent.height * 4;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    NF_RETURN_IF_ERROR(check(vk.vkCreateBuffer(device.handle(), &info, nullptr, &readback->buffer_),
                             "vkCreateBuffer"));

    VkMemoryRequirements requirements{};
    vk.vkGetBufferMemoryRequirements(device.handle(), readback->buffer_, &requirements);
    const auto memory = device.allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!memory) {
        return memory.error();
    }
    readback->memory_ = memory.value();
    NF_RETURN_IF_ERROR(
        check(vk.vkBindBufferMemory(device.handle(), readback->buffer_, readback->memory_, 0),
              "vkBindBufferMemory"));
    return readback;
}

ReadbackBuffer::~ReadbackBuffer() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyBuffer(device_.handle(), buffer_, nullptr);
    vk.vkFreeMemory(device_.handle(), memory_, nullptr);
}

void ReadbackBuffer::record_copy(VkCommandBuffer commands, VkImage image) const {
    const VolkDeviceTable& vk = device_.vk();
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent_.width, extent_.height, 1};
    vk.vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer_, 1,
                              &region);

    // A fence alone does not make GPU writes visible to the CPU.
    VkBufferMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer_;
    barrier.size = VK_WHOLE_SIZE;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

Result<Image> ReadbackBuffer::read() const {
    const VolkDeviceTable& vk = device_.vk();
    Image image;
    image.width = extent_.width;
    image.height = extent_.height;
    image.pixels.resize(std::size_t{extent_.width} * extent_.height * 4);

    void* mapped = nullptr;
    NF_RETURN_IF_ERROR(check(
        vk.vkMapMemory(device_.handle(), memory_, 0, VK_WHOLE_SIZE, 0, &mapped), "vkMapMemory"));
    std::memcpy(image.pixels.data(), mapped, image.pixels.size());
    vk.vkUnmapMemory(device_.handle(), memory_);

    if (swap_red_and_blue_) {
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            std::swap(image.pixels[i], image.pixels[i + 2]);
        }
    }
    return image;
}

} // namespace nf::ray::vulkan
