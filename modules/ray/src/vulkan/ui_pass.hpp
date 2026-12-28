// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/texture_store.hpp"

#include <array>
#include <memory>
#include <optional>

namespace nf::ray::vulkan {

/// How many frames the CPU may prepare before it waits for the GPU.
inline constexpr std::size_t frames_in_flight = 2;

/// Draws interface triangles over the finished picture.
class UiPass {
  public:
    [[nodiscard]] static Result<std::unique_ptr<UiPass>>
    create(const Device& device, const TextureStore& textures, VkFormat colour_format);

    UiPass(const UiPass&) = delete;
    UiPass& operator=(const UiPass&) = delete;
    /// The GPU must be idle.
    ~UiPass();

    [[nodiscard]] VkFormat colour_format() const { return colour_format_; }

    /// Fails when the lists contradict themselves or name a missing texture.
    [[nodiscard]] Status validate(const UiDrawData& ui) const;
    /// Copies the triangles to the GPU. `frame` must have finished its previous use.
    [[nodiscard]] Status upload(const UiDrawData& ui, std::size_t frame);
    /// Draws what was uploaded. Call between vkCmdBeginRendering and vkCmdEndRendering.
    void record(VkCommandBuffer commands, VkExtent2D extent, const UiDrawData& ui,
                std::size_t frame) const;

  private:
    struct FrameBuffers {
        std::optional<Buffer> vertices;
        std::optional<Buffer> indices;
    };

    UiPass(const Device& device, const TextureStore& textures, VkFormat colour_format)
        : device_(device), textures_(textures), colour_format_(colour_format) {}

    const Device& device_;
    const TextureStore& textures_;
    VkFormat colour_format_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    std::array<FrameBuffers, frames_in_flight> buffers_;
};

} // namespace nf::ray::vulkan
