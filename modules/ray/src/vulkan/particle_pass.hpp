// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/particle_simulation.hpp"
#include "vulkan/profiler.hpp"
#include "vulkan/scene_buffers.hpp"

#include <memory>
#include <span>

namespace nf::ray::vulkan {

/// One emitter that is drawn.
struct ParticleDraw {
    std::uint32_t emitter = 0; ///< Its number in the SceneBuffers.
    std::uint32_t instances = 0;
    VkDescriptorSet picture = VK_NULL_HANDLE; ///< From TextureStore. Always needed.
    bool trail = false;                       ///< Its trails, and not the particles themselves.
};

/// Draws the particles of the Nex Particle System over a picture.
class ParticlePass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<ParticlePass>>
    create(const Device& device, const SceneBuffers& scene, VkDescriptorSetLayout environment,
           VkDescriptorSetLayout picture, const ParticleSimulation& simulation,
           VkFormat colour_format, VkSampleCountFlagBits samples);

    ParticlePass(const ParticlePass&) = delete;
    ParticlePass& operator=(const ParticlePass&) = delete;
    /// The GPU must be idle.
    ~ParticlePass();

    /// Uses the viewport and scissor that MeshPass::record() has set. Draws in this order.
    void record(VkCommandBuffer commands, VkDescriptorSet scene, VkDescriptorSet environment,
                VkDescriptorSet points, std::uint32_t view, std::span<const ParticleDraw> draws,
                Profiler& profiler) const;

  private:
    explicit ParticlePass(const Device& device) : device_(device) {}

    const Device& device_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkPipeline trail_pipeline_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
