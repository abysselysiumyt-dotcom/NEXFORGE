// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "vulkan/vulkan_common.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace nf::ray::vulkan {

struct InstanceDesc {
    std::string application_name;
    std::vector<std::string> extensions;
    Validation validation = Validation::Off;
};

/// Owns the VkInstance and the validation message callback.
class Instance {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Instance>> create(const InstanceDesc &desc);

    Instance(const Instance &) = delete;
    Instance &operator=(const Instance &) = delete;
    ~Instance();

    [[nodiscard]] VkInstance handle() const { return handle_; }
    [[nodiscard]] const VolkInstanceTable &vk() const { return vk_; }

    [[nodiscard]] bool validation_active() const { return messenger_ != VK_NULL_HANDLE; }
    [[nodiscard]] std::uint64_t validation_errors() const { return errors_.load(); }
    [[nodiscard]] std::uint64_t validation_warnings() const { return warnings_.load(); }

  private:
    Instance() = default;
    static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
        const VkDebugUtilsMessengerCallbackDataEXT *data, void *user_data);

    VkInstance handle_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VolkInstanceTable vk_{};
    std::atomic<std::uint64_t> errors_{0};
    std::atomic<std::uint64_t> warnings_{0};
};

} // namespace nf::ray::vulkan
