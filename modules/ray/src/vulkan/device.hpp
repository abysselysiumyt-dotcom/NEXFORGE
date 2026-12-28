// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/instance.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace nf::ray::vulkan {

/// A physical device together with what NEXFORGE needs to know about it.
struct PhysicalGpu {
    VkPhysicalDevice handle = VK_NULL_HANDLE;
    GpuInfo info;
    std::uint32_t queue_family = 0; ///< Valid only when info.rejection_reason is empty.
    std::uint32_t max_image_size = 0;
};

/// `surface` may be null, in which case presenting is not required.
[[nodiscard]] Result<std::vector<PhysicalGpu>> find_gpus(const Instance &instance,
                                                         VkSurfaceKHR surface);

/// Owns the logical device and its one queue.
class Device {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Device>>
    create(const Instance &instance, VkSurfaceKHR surface, std::optional<std::uint32_t> gpu_index);

    Device(const Device &) = delete;
    Device &operator=(const Device &) = delete;
    ~Device();

    [[nodiscard]] VkDevice handle() const { return handle_; }
    [[nodiscard]] VkQueue queue() const { return queue_; }
    [[nodiscard]] const PhysicalGpu &gpu() const { return gpu_; }
    [[nodiscard]] const Instance &instance() const { return instance_; }
    [[nodiscard]] const VolkDeviceTable &vk() const { return vk_; }

    [[nodiscard]] Status wait_idle() const;

    /// Allocates memory that satisfies the requirements and has these properties.
    [[nodiscard]] Result<VkDeviceMemory> allocate(const VkMemoryRequirements &requirements,
                                                  VkMemoryPropertyFlags properties) const;

  private:
    Device(const Instance &instance, PhysicalGpu gpu) : instance_(instance), gpu_(std::move(gpu)) {}

    const Instance &instance_;
    PhysicalGpu gpu_;
    VkDevice handle_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VolkDeviceTable vk_{};
    VkPhysicalDeviceMemoryProperties memory_{};
};

} // namespace nf::ray::vulkan
