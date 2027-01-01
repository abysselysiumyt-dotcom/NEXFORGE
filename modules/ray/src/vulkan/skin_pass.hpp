// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/skin.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/scene_buffers.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace nf::ray::vulkan {

/// The weights of a mesh on the GPU, together with what the shader needs to find them.
class SkinWeights {
  public:
    SkinWeights(const Device& device, Buffer weights, VkDescriptorPool pool, VkDescriptorSet set)
        : device_(&device), weights_(std::move(weights)), pool_(pool), set_(set) {}
    SkinWeights(SkinWeights&& other) noexcept
        : device_(other.device_), weights_(std::move(other.weights_)),
          pool_(std::exchange(other.pool_, VK_NULL_HANDLE)), set_(other.set_) {}
    SkinWeights& operator=(SkinWeights&& other) noexcept {
        std::swap(device_, other.device_);
        std::swap(weights_, other.weights_);
        std::swap(pool_, other.pool_);
        std::swap(set_, other.set_);
        return *this;
    }
    ~SkinWeights() {
        if (pool_ != VK_NULL_HANDLE) {
            device_->vk().vkDestroyDescriptorPool(device_->handle(), pool_, nullptr);
        }
    }
    [[nodiscard]] VkDescriptorSet set() const { return set_; }

  private:
    const Device* device_;
    Buffer weights_;
    VkDescriptorPool pool_;
    VkDescriptorSet set_;
};

/// What bends a mesh.
struct Skin {
    Buffer rest; ///< The vertices without bones.
    std::uint32_t vertex_count = 0;
    SkinWeights weights;
    std::vector<Mat4> bones;
    std::optional<std::uint32_t> shown_bone; ///< Its weights are shown as colours.
    /// A box around the points that follow each bone. The last one is for those that do not
    /// only follow bones. Empty ones have a minimum above the maximum.
    struct Box {
        Vec3 low;
        Vec3 high;
    };
    std::vector<Box> reach;
};

/// Bends meshes on the GPU. The result is an ordinary buffer of vertices, so that everything
/// that draws meshes works with them, shadows and materials included.
class SkinPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<SkinPass>> create(const Device& device);

    SkinPass(const SkinPass&) = delete;
    SkinPass& operator=(const SkinPass&) = delete;
    /// The GPU must be idle.
    ~SkinPass();

    /// Connects three buffers with the shader.
    [[nodiscard]] Result<SkinWeights> connect(const Buffer& rest, const Buffer& bent,
                                              Buffer weights) const;

    struct Job {
        const Skin* skin;
        VkBuffer bent;
    };
    /// Copies the bones of all jobs to the GPU. It must be done with this frame.
    [[nodiscard]] Status upload(std::size_t frame, std::span<const Job> jobs);
    /// Does the work, and lets drawing wait for it. Call it outside of rendering.
    void record(VkCommandBuffer commands, std::size_t frame, std::span<const Job> jobs) const;

  private:
    explicit SkinPass(const Device& device) : device_(device) {}

    struct PerFrame {
        std::optional<Buffer> bones;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };
    const Device& device_;
    VkDescriptorSetLayout mesh_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout bones_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    std::array<PerFrame, frames_in_flight> frames_;
};

} // namespace nf::ray::vulkan
