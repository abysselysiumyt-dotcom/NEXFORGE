// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/scene_buffers.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>

namespace nf::ray::vulkan {

/// Lets the GPU work out where all particles are, before anything is drawn.
class ParticleSimulation {
  public:
    [[nodiscard]] static Result<std::unique_ptr<ParticleSimulation>>
    create(const Device& device, const SceneBuffers& scene);

    ParticleSimulation(const ParticleSimulation&) = delete;
    ParticleSimulation& operator=(const ParticleSimulation&) = delete;
    /// The GPU must be idle.
    ~ParticleSimulation();

    /// Makes room for so many vectors. The GPU must be done with this frame.
    [[nodiscard]] Status prepare(std::size_t frame, std::uint32_t points);
    /// How many fit at most.
    [[nodiscard]] std::uint32_t most_points() const;

    /// `emitters` are those in the SceneBuffers. Lets drawing wait for the results. Call it outside
    /// of rendering.
    void record(VkCommandBuffer commands, std::size_t frame, VkDescriptorSet scene,
                std::span<const EmitterData> emitters) const;

    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return points_layout_; }
    [[nodiscard]] VkDescriptorSet descriptor(std::size_t frame) const {
        return frames_.at(frame).set;
    }

  private:
    explicit ParticleSimulation(const Device& device) : device_(device) {}

    struct PerFrame {
        std::optional<Buffer> points;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };
    const Device& device_;
    VkDescriptorSetLayout points_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    std::array<PerFrame, frames_in_flight> frames_;
};

} // namespace nf::ray::vulkan
