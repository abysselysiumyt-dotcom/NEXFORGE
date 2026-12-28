// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace nf::platform {

/// Something Vulkan can present to, such as a window.
///
/// This is the only contract between the window layer and the Vulkan renderer.
/// Handles are opaque here so that neither side's headers include the other's.
class VulkanSurfaceProvider {
  public:
    VulkanSurfaceProvider() = default;
    VulkanSurfaceProvider(const VulkanSurfaceProvider &) = delete;
    VulkanSurfaceProvider &operator=(const VulkanSurfaceProvider &) = delete;
    virtual ~VulkanSurfaceProvider() = default;

    /// Instance extensions that must be enabled before create_surface().
    [[nodiscard]] virtual Result<std::vector<std::string>> required_instance_extensions() const = 0;

    /// Takes a VkInstance and returns a VkSurfaceKHR, which the caller owns.
    [[nodiscard]] virtual Result<std::uint64_t> create_surface(void *vk_instance) const = 0;
};

} // namespace nf::platform
