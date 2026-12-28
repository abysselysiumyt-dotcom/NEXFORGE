// SPDX-License-Identifier: Apache-2.0
#include "vulkan/readback.hpp"

#include <utility>

namespace nf::ray::vulkan {

Result<ReadbackBuffer> ReadbackBuffer::create(const Device& device, VkExtent2D extent,
                                              VkFormat format) {
    const bool rgba = format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_R8G8B8A8_UNORM;
    const bool bgra = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_B8G8R8A8_UNORM;
    if (!rgba && !bgra) {
        return make_error(ErrorCode::Unsupported, "Cannot capture images in VkFormat {}",
                          static_cast<int>(format));
    }
    auto buffer = Buffer::create(device, VkDeviceSize{extent.width} * extent.height * 4,
                                 VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferMemory::Readback);
    if (!buffer) {
        return buffer.error();
    }
    return ReadbackBuffer(device, std::move(buffer).value(), extent, bgra);
}

void ReadbackBuffer::record_copy(VkCommandBuffer commands, VkImage image) const {
    const VolkDeviceTable& vk = device_->vk();
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent_.width, extent_.height, 1};
    vk.vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                              buffer_.handle(), 1, &region);

    // A fence alone does not make GPU writes visible to the CPU.
    VkBufferMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer_.handle();
    barrier.size = VK_WHOLE_SIZE;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

Result<Image> ReadbackBuffer::read() const {
    Image image;
    image.width = extent_.width;
    image.height = extent_.height;
    image.pixels.resize(std::size_t{extent_.width} * extent_.height * 4);
    NF_RETURN_IF_ERROR(buffer_.read(image.pixels.data(), image.pixels.size()));

    if (swap_red_and_blue_) {
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            std::swap(image.pixels[i], image.pixels[i + 2]);
        }
    }
    return image;
}

} // namespace nf::ray::vulkan
