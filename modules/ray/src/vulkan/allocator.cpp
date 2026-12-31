// SPDX-License-Identifier: Apache-2.0
#include "vulkan/allocator.hpp"

#include <array>

// The only file that includes the memory library. Functions are looked up at run
// time, because NEXFORGE does not link to Vulkan.
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

namespace nf::ray::vulkan {

Result<VmaAllocator> create_allocator(const Device& device) {
    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = device.instance().vk().vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo info{};
    info.instance = device.instance().handle();
    info.physicalDevice = device.gpu().handle;
    info.device = device.handle();
    info.vulkanApiVersion = minimum_api_version;
    info.pVulkanFunctions = &functions;
    VmaAllocator allocator = nullptr;
    NF_RETURN_IF_ERROR(check(vmaCreateAllocator(&info, &allocator), "vmaCreateAllocator"));
    return allocator;
}

void destroy_allocator(VmaAllocator allocator) { vmaDestroyAllocator(allocator); }

Result<Buffer> Buffer::create(const Device& device, VkDeviceSize size, VkBufferUsageFlags usage,
                              BufferMemory memory) {
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if (memory == BufferMemory::Upload) {
        allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    } else if (memory == BufferMemory::Readback) {
        allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
    }

    Buffer buffer;
    buffer.allocator_ = device.allocator();
    buffer.size_ = size;
    NF_RETURN_IF_ERROR(check(vmaCreateBuffer(buffer.allocator_, &buffer_info, &allocation_info,
                                             &buffer.handle_, &buffer.allocation_, nullptr),
                             "vmaCreateBuffer"));
    return buffer;
}

Buffer::~Buffer() {
    if (handle_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, handle_, allocation_);
    }
}

void Buffer::swap(Buffer& other) noexcept {
    std::swap(allocator_, other.allocator_);
    std::swap(handle_, other.handle_);
    std::swap(allocation_, other.allocation_);
    std::swap(size_, other.size_);
}

Status Buffer::write(const void* data, VkDeviceSize offset, VkDeviceSize size) const {
    // Also flushes, for memory where that is necessary.
    return check(vmaCopyMemoryToAllocation(allocator_, data, allocation_, offset, size),
                 "vmaCopyMemoryToAllocation");
}

Status Buffer::read(void* data, VkDeviceSize size) const {
    return check(vmaCopyAllocationToMemory(allocator_, allocation_, 0, data, size),
                 "vmaCopyAllocationToMemory");
}

Result<GpuImage> GpuImage::create(const Device& device, VkExtent2D extent, VkFormat format,
                                  VkImageUsageFlags usage, VkImageAspectFlags aspect,
                                  std::uint32_t mip_levels, VkSampleCountFlagBits samples) {
    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {extent.width, extent.height, 1};
    image_info.mipLevels = mip_levels;
    image_info.arrayLayers = 1;
    image_info.samples = samples;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = usage;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return create(device, image_info, aspect);
}

Result<GpuImage> GpuImage::create_volume(const Device& device, std::uint32_t size, VkFormat format,
                                         VkImageUsageFlags usage) {
    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_3D;
    image_info.format = format;
    image_info.extent = {size, size, size};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = usage;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return create(device, image_info, VK_IMAGE_ASPECT_COLOR_BIT);
}

Result<GpuImage> GpuImage::create(const Device& device, const VkImageCreateInfo& image_info,
                                  VkImageAspectFlags aspect) {
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if ((image_info.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                             VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) != 0) {
        // These images are as large as the window and go away when it is resized, so
        // they should not leave holes in memory shared with other resources.
        allocation_info.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    }

    GpuImage image;
    image.device_ = &device;
    image.extent_ = {image_info.extent.width, image_info.extent.height};
    NF_RETURN_IF_ERROR(check(vmaCreateImage(device.allocator(), &image_info, &allocation_info,
                                            &image.handle_, &image.allocation_, nullptr),
                             "vmaCreateImage"));
    const auto view = create_image_view(
        device, image.handle_, image_info.format, aspect, image_info.mipLevels,
        image_info.imageType == VK_IMAGE_TYPE_3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D);
    if (!view) {
        return view.error();
    }
    image.view_ = view.value();
    return image;
}

GpuImage::~GpuImage() {
    if (device_ != nullptr) {
        device_->vk().vkDestroyImageView(device_->handle(), view_, nullptr);
        vmaDestroyImage(device_->allocator(), handle_, allocation_);
    }
}

void GpuImage::swap(GpuImage& other) noexcept {
    std::swap(device_, other.device_);
    std::swap(handle_, other.handle_);
    std::swap(view_, other.view_);
    std::swap(allocation_, other.allocation_);
    std::swap(extent_, other.extent_);
}

Result<VkImageView> create_image_view(const Device& device, VkImage image, VkFormat format,
                                      VkImageAspectFlags aspect, std::uint32_t mip_levels,
                                      VkImageViewType type) {
    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = image;
    info.viewType = type;
    info.format = format;
    info.subresourceRange = {aspect, 0, mip_levels, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    NF_RETURN_IF_ERROR(check(device.vk().vkCreateImageView(device.handle(), &info, nullptr, &view),
                             "vkCreateImageView"));
    return view;
}

std::uint64_t memory_in_use(const Device& device) {
    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> heaps{};
    vmaGetHeapBudgets(device.allocator(), heaps.data());
    std::uint64_t bytes = 0;
    for (const VmaBudget& heap : heaps) { // Those that do not exist stay at zero.
        bytes += heap.statistics.allocationBytes;
    }
    return bytes;
}

} // namespace nf::ray::vulkan
