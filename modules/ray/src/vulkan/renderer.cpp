// SPDX-License-Identifier: Apache-2.0
#include "nexforge/ray/renderer.hpp"

#include "nexforge/core/log.hpp"
#include "vulkan/device.hpp"
#include "vulkan/frame_target.hpp"
#include "vulkan/instance.hpp"
#include "vulkan/swapchain.hpp"
#include "vulkan/triangle_pass.hpp"

#include <array>
#include <limits>

namespace nf::ray {
namespace {

using namespace vulkan;

/// How many frames the CPU may prepare before it waits for the GPU.
constexpr std::size_t frames_in_flight = 2;
constexpr std::uint64_t no_timeout = std::numeric_limits<std::uint64_t>::max();

/// Resources one in-flight frame uses. Reused once its fence is signalled.
struct Frame {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkSemaphore image_acquired = VK_NULL_HANDLE;
    VkFence finished = VK_NULL_HANDLE;
};

/// What the current frame draws into.
struct Target {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
};

struct ImageUse {
    VkImageLayout layout;
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 access;
};

void transition(const VolkDeviceTable &vk, VkCommandBuffer commands, VkImage image, ImageUse from,
                ImageUse to) {
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = from.stage;
    barrier.srcAccessMask = from.access;
    barrier.dstStageMask = to.stage;
    barrier.dstAccessMask = to.access;
    barrier.oldLayout = from.layout;
    barrier.newLayout = to.layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

} // namespace

class Renderer::Impl {
  public:
    Impl() = default;
    Impl(const Impl &) = delete;
    Impl &operator=(const Impl &) = delete;
    ~Impl();

    [[nodiscard]] Status initialise(const RendererDesc &desc);
    /// `capture` may be null. If it is not, it receives the frame's pixels.
    [[nodiscard]] Result<FrameOutcome> render(const FrameInput &input,
                                              std::optional<Image> *capture);

    [[nodiscard]] const GpuInfo &gpu() const { return device_->gpu().info; }
    [[nodiscard]] RendererStats stats() const;

  private:
    [[nodiscard]] Status create_frames();
    /// Creates or resizes the swapchain or offscreen image if necessary.
    /// Returns false when there is nothing to draw to.
    [[nodiscard]] Result<bool> prepare_target(Extent extent);
    /// Returns false when the swapchain has to be rebuilt first.
    [[nodiscard]] Result<bool> acquire_image(const Frame &frame);
    [[nodiscard]] Target current_target() const;
    [[nodiscard]] Status record(const Frame &frame, const Target &target, Colour clear_colour,
                                const ReadbackBuffer *readback) const;
    [[nodiscard]] Status submit(const Frame &frame);
    [[nodiscard]] Status present();

    // Destroyed in reverse order, so each object outlives the ones that use it.
    std::unique_ptr<Instance> instance_;
    std::unique_ptr<Surface> surface_;
    std::unique_ptr<Device> device_;
    std::unique_ptr<Swapchain> swapchain_;       // Only with a surface.
    std::unique_ptr<OffscreenTarget> offscreen_; // Only without one.
    std::unique_ptr<TrianglePass> triangle_;

    std::array<Frame, frames_in_flight> frames_{};
    std::size_t frame_index_ = 0;
    std::uint32_t image_index_ = 0;
    Extent requested_extent_;
    bool target_outdated_ = true;
    bool vsync_ = true;
    RendererStats stats_;
};

Status Renderer::Impl::initialise(const RendererDesc &desc) {
    vsync_ = desc.vsync;

    InstanceDesc instance_desc{desc.application_name, {}, desc.validation};
    if (desc.surface != nullptr) {
        auto extensions = desc.surface->required_instance_extensions();
        if (!extensions) {
            return extensions.error();
        }
        instance_desc.extensions = std::move(extensions).value();
    }
    auto instance = Instance::create(instance_desc);
    if (!instance) {
        return instance.error();
    }
    instance_ = std::move(instance).value();

    if (desc.surface != nullptr) {
        auto surface = Surface::create(*instance_, *desc.surface);
        if (!surface) {
            return surface.error();
        }
        surface_ = std::move(surface).value();
    }

    auto device =
        Device::create(*instance_, surface_ ? surface_->handle() : VK_NULL_HANDLE, desc.gpu_index);
    if (!device) {
        return device.error();
    }
    device_ = std::move(device).value();
    return create_frames();
}

Status Renderer::Impl::create_frames() {
    const VolkDeviceTable &vk = device_->vk();
    for (Frame &frame : frames_) {
        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_info.queueFamilyIndex = device_->gpu().queue_family;
        NF_RETURN_IF_ERROR(
            check(vk.vkCreateCommandPool(device_->handle(), &pool_info, nullptr, &frame.pool),
                  "vkCreateCommandPool"));

        VkCommandBufferAllocateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        buffer_info.commandPool = frame.pool;
        buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        buffer_info.commandBufferCount = 1;
        NF_RETURN_IF_ERROR(
            check(vk.vkAllocateCommandBuffers(device_->handle(), &buffer_info, &frame.commands),
                  "vkAllocateCommandBuffers"));

        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        NF_RETURN_IF_ERROR(check(vk.vkCreateSemaphore(device_->handle(), &semaphore_info, nullptr,
                                                      &frame.image_acquired),
                                 "vkCreateSemaphore"));

        // Starts signalled, because the first frame has nothing to wait for.
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        NF_RETURN_IF_ERROR(
            check(vk.vkCreateFence(device_->handle(), &fence_info, nullptr, &frame.finished),
                  "vkCreateFence"));
    }
    return {};
}

Renderer::Impl::~Impl() {
    if (!device_) {
        return;
    }
    if (const Status idle = device_->wait_idle(); !idle) {
        log::error("ray", idle.error());
    }
    const VolkDeviceTable &vk = device_->vk();
    for (const Frame &frame : frames_) {
        vk.vkDestroyFence(device_->handle(), frame.finished, nullptr);
        vk.vkDestroySemaphore(device_->handle(), frame.image_acquired, nullptr);
        vk.vkDestroyCommandPool(device_->handle(), frame.pool, nullptr);
    }
}

Result<bool> Renderer::Impl::prepare_target(Extent extent) {
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }
    const std::uint32_t max_size = device_->gpu().max_image_size;
    if (extent.width > max_size || extent.height > max_size) {
        return make_error(ErrorCode::InvalidArgument,
                          "Cannot render at {}x{}: this GPU's limit is {}x{}", extent.width,
                          extent.height, max_size, max_size);
    }
    const bool exists = swapchain_ != nullptr || offscreen_ != nullptr;
    if (exists && !target_outdated_ && extent == requested_extent_) {
        return true;
    }

    NF_RETURN_IF_ERROR(device_->wait_idle());
    VkFormat format = OffscreenTarget::format;
    if (surface_) {
        auto swapchain =
            Swapchain::create(*device_, surface_->handle(), extent, vsync_, swapchain_.get());
        if (!swapchain) {
            return swapchain.error();
        }
        if (!swapchain.value()) {
            return false;
        }
        swapchain_ = std::move(swapchain).value();
        format = swapchain_->format();
    } else {
        offscreen_.reset();
        auto offscreen = OffscreenTarget::create(*device_, {extent.width, extent.height});
        if (!offscreen) {
            return offscreen.error();
        }
        offscreen_ = std::move(offscreen).value();
    }
    if (exists) {
        ++stats_.target_rebuilds;
    }
    requested_extent_ = extent;
    target_outdated_ = false;

    // The pixel format can change when a window moves to another monitor.
    if (!triangle_ || triangle_->colour_format() != format) {
        auto triangle = TrianglePass::create(*device_, format);
        if (!triangle) {
            return triangle.error();
        }
        triangle_ = std::move(triangle).value();
    }
    return true;
}

Result<bool> Renderer::Impl::acquire_image(const Frame &frame) {
    if (!swapchain_) {
        return true;
    }
    const VkResult result =
        device_->vk().vkAcquireNextImageKHR(device_->handle(), swapchain_->handle(), no_timeout,
                                            frame.image_acquired, VK_NULL_HANDLE, &image_index_);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        target_outdated_ = true;
        return false;
    }
    if (result == VK_SUBOPTIMAL_KHR) {
        // The image is usable and its semaphore will be signalled, so finish
        // this frame and rebuild before the next one.
        target_outdated_ = true;
        return true;
    }
    NF_RETURN_IF_ERROR(check(result, "vkAcquireNextImageKHR"));
    return true;
}

Target Renderer::Impl::current_target() const {
    if (swapchain_) {
        const SwapchainImage &image = swapchain_->image(image_index_);
        return {image.image, image.view, swapchain_->format(), swapchain_->extent()};
    }
    return {offscreen_->image(), offscreen_->view(), OffscreenTarget::format, offscreen_->extent()};
}

Status Renderer::Impl::record(const Frame &frame, const Target &target, Colour clear_colour,
                              const ReadbackBuffer *readback) const {
    const VolkDeviceTable &vk = device_->vk();
    const VkCommandBuffer commands = frame.commands;

    NF_RETURN_IF_ERROR(
        check(vk.vkResetCommandPool(device_->handle(), frame.pool, 0), "vkResetCommandPool"));
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    NF_RETURN_IF_ERROR(
        check(vk.vkBeginCommandBuffer(commands, &begin_info), "vkBeginCommandBuffer"));

    constexpr ImageUse drawing{VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    constexpr ImageUse copying{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                               VK_ACCESS_2_TRANSFER_READ_BIT};
    // The stage is what links this layout change to the render_finished semaphore
    // that submit() signals. With STAGE_NONE presenting could start too early.
    constexpr ImageUse presenting{VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                  VK_ACCESS_2_NONE};

    // The old contents are not needed, hence UNDEFINED. The source stages order
    // this after the previous use: for a swapchain image that is the acquire
    // semaphore, which submit() waits for at the colour output stage; for the
    // offscreen image it is the previous frame's drawing and copying.
    constexpr ImageUse previous{VK_IMAGE_LAYOUT_UNDEFINED,
                                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                                    VK_PIPELINE_STAGE_2_COPY_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    transition(vk, commands, target.image, previous, drawing);

    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = target.view;
    attachment.imageLayout = drawing.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue.color = {
        {clear_colour.r, clear_colour.g, clear_colour.b, clear_colour.a}};
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, target.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &attachment;

    vk.vkCmdBeginRendering(commands, &rendering);
    triangle_->record(commands, target.extent);
    vk.vkCmdEndRendering(commands);

    ImageUse last = drawing;
    if (readback != nullptr) {
        transition(vk, commands, target.image, last, copying);
        readback->record_copy(commands, target.image);
        last = copying;
    }
    if (swapchain_) {
        transition(vk, commands, target.image, last, presenting);
    }
    return check(vk.vkEndCommandBuffer(commands), "vkEndCommandBuffer");
}

Status Renderer::Impl::submit(const Frame &frame) {
    const VolkDeviceTable &vk = device_->vk();
    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = frame.commands;

    VkSemaphoreSubmitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = frame.image_acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSemaphoreSubmitInfo signal{};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 info{};
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &commands;
    if (swapchain_) {
        signal.semaphore = swapchain_->image(image_index_).render_finished;
        info.waitSemaphoreInfoCount = 1;
        info.pWaitSemaphoreInfos = &wait;
        info.signalSemaphoreInfoCount = 1;
        info.pSignalSemaphoreInfos = &signal;
    }
    return check(vk.vkQueueSubmit2(device_->queue(), 1, &info, frame.finished), "vkQueueSubmit2");
}

Status Renderer::Impl::present() {
    if (!swapchain_) {
        return {};
    }
    const VkSwapchainKHR swapchain = swapchain_->handle();
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &swapchain_->image(image_index_).render_finished;
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain;
    info.pImageIndices = &image_index_;
    const VkResult result = device_->vk().vkQueuePresentKHR(device_->queue(), &info);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        target_outdated_ = true;
        return {};
    }
    return check(result, "vkQueuePresentKHR");
}

Result<FrameOutcome> Renderer::Impl::render(const FrameInput &input,
                                            std::optional<Image> *capture) {
    const VolkDeviceTable &vk = device_->vk();
    const Frame &frame = frames_[frame_index_];
    NF_RETURN_IF_ERROR(
        check(vk.vkWaitForFences(device_->handle(), 1, &frame.finished, VK_TRUE, no_timeout),
              "vkWaitForFences"));

    // While a window is being resized the swapchain can go out of date between
    // creating it and using it. Try twice, then leave it for the next frame.
    bool ready = false;
    for (int attempt = 0; attempt < 2 && !ready; ++attempt) {
        const auto prepared = prepare_target(input.extent);
        if (!prepared) {
            return prepared.error();
        }
        if (!prepared.value()) {
            return FrameOutcome::Skipped;
        }
        const auto acquired = acquire_image(frame);
        if (!acquired) {
            return acquired.error();
        }
        ready = acquired.value();
    }
    if (!ready) {
        return FrameOutcome::Skipped;
    }

    const Target target = current_target();
    std::unique_ptr<ReadbackBuffer> readback;
    Status readback_status;
    if (capture != nullptr) {
        if (swapchain_ && !swapchain_->can_capture()) {
            readback_status = make_error(ErrorCode::Unsupported,
                                         "This driver does not allow capturing window contents");
        } else if (auto created = ReadbackBuffer::create(*device_, target.extent, target.format)) {
            readback = std::move(created).value();
        } else {
            readback_status = created.error();
        }
        // Even if capturing failed, the acquired image still has to be drawn
        // and presented. The error is returned after that.
    }

    NF_RETURN_IF_ERROR(record(frame, target, input.clear_colour, readback.get()));
    // Reset only when a submit is certain to follow. Otherwise the next wait on
    // this fence would never end.
    NF_RETURN_IF_ERROR(
        check(vk.vkResetFences(device_->handle(), 1, &frame.finished), "vkResetFences"));
    NF_RETURN_IF_ERROR(submit(frame));

    if (readback) {
        // Wait before anything below can return and destroy the buffer.
        NF_RETURN_IF_ERROR(
            check(vk.vkWaitForFences(device_->handle(), 1, &frame.finished, VK_TRUE, no_timeout),
                  "vkWaitForFences"));
    }
    NF_RETURN_IF_ERROR(present());
    frame_index_ = (frame_index_ + 1) % frames_.size();
    ++stats_.frames_rendered;

    NF_RETURN_IF_ERROR(readback_status);
    if (readback) {
        auto image = readback->read();
        if (!image) {
            return image.error();
        }
        *capture = std::move(image).value();
    }
    return FrameOutcome::Rendered;
}

RendererStats Renderer::Impl::stats() const {
    RendererStats stats = stats_;
    stats.validation_active = instance_->validation_active();
    stats.validation_errors = instance_->validation_errors();
    stats.validation_warnings = instance_->validation_warnings();
    return stats;
}

Result<std::vector<GpuInfo>> list_gpus() {
    const auto instance = Instance::create({"NEXFORGE", {}, Validation::Off});
    if (!instance) {
        return instance.error();
    }
    const auto gpus = find_gpus(*instance.value(), VK_NULL_HANDLE);
    if (!gpus) {
        return gpus.error();
    }
    std::vector<GpuInfo> infos;
    for (const PhysicalGpu &gpu : gpus.value()) {
        infos.push_back(gpu.info);
    }
    return infos;
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::~Renderer() = default;

Result<std::unique_ptr<Renderer>> Renderer::create(const RendererDesc &desc) {
    auto impl = std::make_unique<Impl>();
    NF_RETURN_IF_ERROR(impl->initialise(desc));
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

Result<FrameOutcome> Renderer::render(const FrameInput &input) {
    return impl_->render(input, nullptr);
}

Result<std::optional<Image>> Renderer::render_and_capture(const FrameInput &input) {
    std::optional<Image> image;
    const auto outcome = impl_->render(input, &image);
    if (!outcome) {
        return outcome.error();
    }
    return image;
}

const GpuInfo &Renderer::gpu() const { return impl_->gpu(); }
RendererStats Renderer::stats() const { return impl_->stats(); }

} // namespace nf::ray
