// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/device.hpp"

#include <utility>

// The memory library stays behind these classes. See ADR-0010.
namespace nf::ray::vulkan {

enum class BufferMemory {
    Gpu,      ///< Fast for the GPU. The CPU cannot access it.
    Upload,   ///< Written by the CPU, copied from by the GPU.
    Readback, ///< Copied to by the GPU, read by the CPU.
};

/// Owns a buffer and its memory. The GPU must be done with it when it is destroyed.
class Buffer {
  public:
    [[nodiscard]] static Result<Buffer> create(const Device& device, VkDeviceSize size,
                                               VkBufferUsageFlags usage, BufferMemory memory);

    Buffer(Buffer&& other) noexcept { swap(other); }
    Buffer& operator=(Buffer&& other) noexcept {
        Buffer(std::move(other)).swap(*this);
        return *this;
    }
    ~Buffer();

    [[nodiscard]] VkBuffer handle() const { return handle_; }
    [[nodiscard]] VkDeviceSize size() const { return size_; }

    /// Copies into an Upload buffer.
    [[nodiscard]] Status write(const void* data, VkDeviceSize offset, VkDeviceSize size) const;
    /// Copies the start of a Readback buffer out.
    [[nodiscard]] Status read(void* data, VkDeviceSize size) const;

  private:
    Buffer() = default;
    void swap(Buffer& other) noexcept;

    VmaAllocator allocator_ = nullptr;
    VkBuffer handle_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    VkDeviceSize size_ = 0;
};

/// Owns an image in GPU memory, and a view of all its mip levels.
class GpuImage {
  public:
    [[nodiscard]] static Result<GpuImage>
    create(const Device& device, VkExtent2D extent, VkFormat format, VkImageUsageFlags usage,
           VkImageAspectFlags aspect, std::uint32_t mip_levels = 1,
           VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    /// A cube with `size` points along each side.
    [[nodiscard]] static Result<GpuImage> create_volume(const Device& device, std::uint32_t size,
                                                        VkFormat format, VkImageUsageFlags usage);

    GpuImage(GpuImage&& other) noexcept { swap(other); }
    GpuImage& operator=(GpuImage&& other) noexcept {
        GpuImage(std::move(other)).swap(*this);
        return *this;
    }
    ~GpuImage();

    [[nodiscard]] VkImage handle() const { return handle_; }
    [[nodiscard]] VkImageView view() const { return view_; }
    [[nodiscard]] VkExtent2D extent() const { return extent_; }

  private:
    GpuImage() = default;
    [[nodiscard]] static Result<GpuImage>
    create(const Device& device, const VkImageCreateInfo& image_info, VkImageAspectFlags aspect);
    void swap(GpuImage& other) noexcept;

    const Device* device_ = nullptr;
    VkImage handle_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    VkExtent2D extent_{};
};

[[nodiscard]] Result<VkImageView> create_image_view(const Device& device, VkImage image,
                                                    VkFormat format, VkImageAspectFlags aspect,
                                                    std::uint32_t mip_levels = 1,
                                                    VkImageViewType type = VK_IMAGE_VIEW_TYPE_2D);

/// Used by Device, which owns the allocator.
[[nodiscard]] Result<VmaAllocator> create_allocator(const Device& device);
void destroy_allocator(VmaAllocator allocator);
/// How many bytes all buffers and images take together.
[[nodiscard]] std::uint64_t memory_in_use(const Device& device);

} // namespace nf::ray::vulkan
