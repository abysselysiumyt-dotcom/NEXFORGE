// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/draw_list.hpp"
#include "vulkan/profiler.hpp"
#include "vulkan/scene_buffers.hpp"

#include <memory>
#include <span>

namespace nf::ray::vulkan {

/// Draws opaque meshes with depth testing, materials and lights.
class MeshPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<MeshPass>>
    create(const Device& device, const SceneBuffers& scene, const MaterialStore& materials,
           VkDescriptorSetLayout environment, VkFormat colour_format,
           VkSampleCountFlagBits samples);

    MeshPass(const MeshPass&) = delete;
    MeshPass& operator=(const MeshPass&) = delete;
    /// The GPU must be idle.
    ~MeshPass();

    /// Makes what is needed to draw these. Call it before record().
    [[nodiscard]] Status prepare(std::span<const Batch> batches) const;

    /// The format of the images this pass can draw to.
    [[nodiscard]] VkFormat colour_format() const { return colour_format_; }

    /// Call between vkCmdBeginRendering and vkCmdEndRendering, with a depth
    /// attachment that was cleared to 0. `scene` holds the uploaded data, in which the view
    /// is number `view`.
    void record(VkCommandBuffer commands, VkExtent2D extent, VkDescriptorSet scene,
                VkDescriptorSet environment, std::uint32_t view, std::span<const Batch> batches,
                Profiler& profiler) const;

  private:
    MeshPass(const Device& device, VkFormat colour_format, VkSampleCountFlagBits samples)
        : device_(device), colour_format_(colour_format), samples_(samples) {}
    [[nodiscard]] Result<VkPipeline> make_pipeline(const ShaderModule& fragment,
                                                   const GpuShader* program) const;

    const Device& device_;
    VkFormat colour_format_;
    VkSampleCountFlagBits samples_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace nf::ray::vulkan
