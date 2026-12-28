// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/device.hpp"

#include <functional>
#include <memory>

namespace nf::ray::vulkan {

/// Runs short GPU jobs, such as copying loaded data, and waits for each one.
class Uploader {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Uploader>> create(const Device& device);

    Uploader(const Uploader&) = delete;
    Uploader& operator=(const Uploader&) = delete;
    ~Uploader();

    /// Records with `record`, submits, and returns when the GPU is done.
    [[nodiscard]] Status run(const std::function<void(VkCommandBuffer)>& record) const;

  private:
    explicit Uploader(const Device& device) : device_(device) {}

    const Device& device_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer commands_ = VK_NULL_HANDLE;
    VkFence finished_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
