// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/uploader.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace nf::ray::vulkan {

inline constexpr VkFormat texture_format = VK_FORMAT_R8G8B8A8_SRGB;

struct GpuTexture {
    GpuImage colour;
    std::optional<GpuImage> depth; ///< Only for textures that can be rendered to.
    VkDescriptorSet descriptor = VK_NULL_HANDLE;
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

    [[nodiscard]] Result<TextureHandle> add(const Image& image);
    /// Starts out black.
    [[nodiscard]] Result<TextureHandle> add_render_target(VkExtent2D extent);
    [[nodiscard]] const GpuTexture* find(TextureHandle handle) const {
        return textures_.find(handle);
    }
    [[nodiscard]] Status remove(TextureHandle handle, std::uint64_t last_submitted_frame);
    void collect(std::uint64_t last_finished_frame);

    [[nodiscard]] std::size_t size() const { return textures_.size(); }
    /// One combined image and sampler at binding 0, for the fragment shader.
    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return layout_; }

  private:
    struct Retired {
        GpuTexture texture;
        std::uint64_t last_frame;
    };

    TextureStore(const Device& device, const Uploader& uploader)
        : device_(device), uploader_(uploader) {}
    [[nodiscard]] Status check_size(std::uint32_t width, std::uint32_t height) const;
    [[nodiscard]] Result<TextureHandle> insert(GpuTexture texture);

    const Device& device_;
    const Uploader& uploader_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    HandlePool<GpuTexture, TextureTag> textures_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
