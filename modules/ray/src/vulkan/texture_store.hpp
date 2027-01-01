// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/uploader.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace nf::ray::vulkan {

inline constexpr VkFormat texture_format = VK_FORMAT_R8G8B8A8_SRGB;

struct GpuTexture {
    GpuImage colour;
    std::optional<GpuImage> depth;               ///< Only for textures that can be rendered to.
    std::optional<GpuImage> samples;             ///< Drawn to instead, for smooth edges.
    VkDescriptorSet descriptor = VK_NULL_HANDLE; ///< For showing it in the interface.
    VkSampler sampler = VK_NULL_HANDLE;
    std::uint32_t users = 0; ///< Materials that need it.
};

/// Owns all textures. Removed ones are kept as long as MeshStore keeps meshes.
class TextureStore {
  public:
    [[nodiscard]] static Result<std::unique_ptr<TextureStore>> create(const Device& device,
                                                                      const Uploader& uploader);

    TextureStore(const TextureStore&) = delete;
    TextureStore& operator=(const TextureStore&) = delete;
    /// The GPU must be idle.
    ~TextureStore();

    [[nodiscard]] Result<TextureHandle> add(const Image& image, const TextureOptions& options);
    /// Starts out black.
    [[nodiscard]] Result<TextureHandle> add_render_target(VkExtent2D extent, bool smooth_edges);
    [[nodiscard]] const GpuTexture* find(TextureHandle handle) const {
        return textures_.find(handle);
    }
    [[nodiscard]] GpuTexture* find(TextureHandle handle) { return textures_.find(handle); }
    /// Also finds what was removed since the last frame, because the interface may have been
    /// put together before that. Call it after collect().
    [[nodiscard]] const GpuTexture* find_shown(TextureHandle handle) const;
    [[nodiscard]] Status remove(TextureHandle handle, std::uint64_t last_submitted_frame);
    void collect(std::uint64_t last_finished_frame);

    [[nodiscard]] std::size_t size() const { return textures_.size(); }
    /// One combined image and sampler at binding 0, for the fragment shader.
    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return layout_; }

  private:
    struct Retired {
        GpuTexture texture;
        std::uint64_t last_frame;
        TextureHandle handle;
        int frames = 0; ///< That began since then.
    };

    TextureStore(const Device& device, const Uploader& uploader)
        : device_(device), uploader_(uploader) {}
    [[nodiscard]] Status check_size(std::uint32_t width, std::uint32_t height) const;
    [[nodiscard]] Result<TextureHandle> insert(GpuTexture texture);
    [[nodiscard]] Result<VkSampler> sampler_for(const TextureOptions& options);

    const Device& device_;
    const Uploader& uploader_;
    std::array<VkSampler, 18> samplers_{}; ///< Made when first needed. See sampler_for().
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    HandlePool<GpuTexture, TextureTag> textures_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
