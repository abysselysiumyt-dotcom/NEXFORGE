// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/profiler.hpp"
#include "vulkan/scene_buffers.hpp"

#include <memory>
#include <span>
#include <vector>

namespace nf::ray::vulkan {

/// One piece of water that is drawn.
struct WaterDraw {
    std::uint32_t water = 0; ///< Its number in the SceneBuffers.
    std::uint32_t cells = 0;
    bool endless = false;
};

/// What the shaders need to know. `slow` is for computers without a real GPU. Leaves
/// WaterData::ripple_first as it is.
[[nodiscard]] WaterData water_data(const Water& water, const Vec4& eye, bool slow);

/// Draws water over a picture, of which Environment has a copy with its depth.
class WaterPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<WaterPass>>
    create(const Device& device, const SceneBuffers& scene, VkDescriptorSetLayout environment,
           VkFormat colour_format, VkSampleCountFlagBits samples);

    WaterPass(const WaterPass&) = delete;
    WaterPass& operator=(const WaterPass&) = delete;
    /// The GPU must be idle.
    ~WaterPass();

    /// Uses the viewport and scissor that MeshPass::record() has set. Draws in this order.
    void record(VkCommandBuffer commands, VkDescriptorSet scene, VkDescriptorSet environment,
                std::uint32_t view, std::span<const WaterDraw> draws, Profiler& profiler) const;

  private:
    explicit WaterPass(const Device& device) : device_(device) {}

    const Device& device_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline surface_ = VK_NULL_HANDLE;
    VkPipeline inside_ = VK_NULL_HANDLE; ///< For a camera that is in the water.
};

} // namespace nf::ray::vulkan
