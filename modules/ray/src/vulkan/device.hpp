// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/instance.hpp"

#include <memory>
#include <optional>
#include <vector>

// Declared here so that only allocator.cpp needs the memory library's header.
struct VmaAllocator_T;
struct VmaAllocation_T;
using VmaAllocator = VmaAllocator_T*;
using VmaAllocation = VmaAllocation_T*;

namespace nf::ray::vulkan {

/// How many frames the CPU may prepare before it waits for the GPU.
inline constexpr std::size_t frames_in_flight = 2;

/// The clock of a GPU, as far as measuring needs it.
struct GpuClock {
    float nanoseconds_per_tick = 1.0F;
    /// The others are always zero, so the clock starts anew when these run out. 0: no clock.
    std::uint32_t valid_bits = 64;
};

/// A physical device together with what NEXFORGE needs to know about it.
struct PhysicalGpu {
    VkPhysicalDevice handle = VK_NULL_HANDLE;
    GpuInfo info;
    std::uint32_t queue_family = 0; ///< Valid only when info.rejection_reason is empty.
    std::uint32_t max_image_size = 0;
    std::uint32_t max_storage_buffer = 0; ///< In bytes.
    GpuClock clock;                       ///< Valid under the same condition.
};

/// Reversed depth needs floating point to benefit from it.
/// How many points of each pixel are looked at for smooth edges. Every GPU can do four.
inline constexpr VkSampleCountFlagBits smooth_samples = VK_SAMPLE_COUNT_4_BIT;
inline constexpr VkFormat depth_format = VK_FORMAT_D32_SFLOAT;
/// For depth images of pictures. Those with one sample are copied for water, others are resolved.
[[nodiscard]] constexpr VkImageUsageFlags depth_usage(VkSampleCountFlagBits samples) {
    return VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
           (samples == VK_SAMPLE_COUNT_1_BIT ? VkImageUsageFlags{VK_IMAGE_USAGE_TRANSFER_SRC_BIT}
                                             : 0U);
}

/// `surface` may be null, in which case presenting is not required.
[[nodiscard]] Result<std::vector<PhysicalGpu>> find_gpus(const Instance& instance,
                                                         VkSurfaceKHR surface);

/// Owns the logical device and its one queue.
class Device {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Device>>
    create(const Instance& instance, VkSurfaceKHR surface, std::optional<std::uint32_t> gpu_index);

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    ~Device();

    [[nodiscard]] VkDevice handle() const { return handle_; }
    [[nodiscard]] VkQueue queue() const { return queue_; }
    /// Whether it can draw only the edges of triangles.
    [[nodiscard]] bool has_wireframe() const { return wireframe_; }
    [[nodiscard]] const PhysicalGpu& gpu() const { return gpu_; }
    [[nodiscard]] const Instance& instance() const { return instance_; }
    [[nodiscard]] const VolkDeviceTable& vk() const { return vk_; }

    [[nodiscard]] VmaAllocator allocator() const { return allocator_; }

    [[nodiscard]] Status wait_idle() const;

  private:
    Device(const Instance& instance, PhysicalGpu gpu) : instance_(instance), gpu_(std::move(gpu)) {}

    const Instance& instance_;
    PhysicalGpu gpu_;
    bool wireframe_ = false;
    VkDevice handle_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VolkDeviceTable vk_{};
    VmaAllocator allocator_ = nullptr;
};

} // namespace nf::ray::vulkan
