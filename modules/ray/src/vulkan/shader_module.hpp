// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/device.hpp"

#include <span>

namespace nf::ray::vulkan {

/// Destroys the module when the pipeline that used it has been created.
class ShaderModule {
  public:
    explicit ShaderModule(const Device& device) : device_(device) {}
    ShaderModule(const ShaderModule&) = delete;
    ShaderModule& operator=(const ShaderModule&) = delete;
    ~ShaderModule() { device_.vk().vkDestroyShaderModule(device_.handle(), handle_, nullptr); }

    [[nodiscard]] Status load(std::span<const std::uint32_t> code) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size_bytes();
        info.pCode = code.data();
        return check(device_.vk().vkCreateShaderModule(device_.handle(), &info, nullptr, &handle_),
                     "vkCreateShaderModule");
    }

    [[nodiscard]] VkPipelineShaderStageCreateInfo stage(VkShaderStageFlagBits stage) const {
        VkPipelineShaderStageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage = stage;
        info.module = handle_;
        info.pName = "main";
        return info;
    }

  private:
    const Device& device_;
    VkShaderModule handle_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
