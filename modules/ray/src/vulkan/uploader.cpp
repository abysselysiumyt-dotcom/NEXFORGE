// SPDX-License-Identifier: Apache-2.0
#include "vulkan/uploader.hpp"

#include <limits>

namespace nf::ray::vulkan {

Result<std::unique_ptr<Uploader>> Uploader::create(const Device& device) {
    const VolkDeviceTable& vk = device.vk();
    std::unique_ptr<Uploader> uploader(new Uploader(device));

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = device.gpu().queue_family;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateCommandPool(device.handle(), &pool_info, nullptr, &uploader->pool_),
              "vkCreateCommandPool"));

    VkCommandBufferAllocateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    buffer_info.commandPool = uploader->pool_;
    buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    buffer_info.commandBufferCount = 1;
    NF_RETURN_IF_ERROR(
        check(vk.vkAllocateCommandBuffers(device.handle(), &buffer_info, &uploader->commands_),
              "vkAllocateCommandBuffers"));

    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    NF_RETURN_IF_ERROR(
        check(vk.vkCreateFence(device.handle(), &fence_info, nullptr, &uploader->finished_),
              "vkCreateFence"));
    return uploader;
}

Uploader::~Uploader() {
    const VolkDeviceTable& vk = device_.vk();
    vk.vkDestroyFence(device_.handle(), finished_, nullptr);
    vk.vkDestroyCommandPool(device_.handle(), pool_, nullptr);
}

Status Uploader::run(const std::function<void(VkCommandBuffer)>& record) const {
    const VolkDeviceTable& vk = device_.vk();
    NF_RETURN_IF_ERROR(
        check(vk.vkResetCommandPool(device_.handle(), pool_, 0), "vkResetCommandPool"));
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    NF_RETURN_IF_ERROR(
        check(vk.vkBeginCommandBuffer(commands_, &begin_info), "vkBeginCommandBuffer"));
    record(commands_);
    NF_RETURN_IF_ERROR(check(vk.vkEndCommandBuffer(commands_), "vkEndCommandBuffer"));

    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = commands_;
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    NF_RETURN_IF_ERROR(
        check(vk.vkQueueSubmit2(device_.queue(), 1, &submit, finished_), "vkQueueSubmit2"));
    NF_RETURN_IF_ERROR(check(vk.vkWaitForFences(device_.handle(), 1, &finished_, VK_TRUE,
                                                std::numeric_limits<std::uint64_t>::max()),
                             "vkWaitForFences"));
    return check(vk.vkResetFences(device_.handle(), 1, &finished_), "vkResetFences");
}

} // namespace nf::ray::vulkan
