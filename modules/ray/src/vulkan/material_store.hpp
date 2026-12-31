// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/texture_store.hpp"

#include <array>
#include <memory>
#include <vector>

namespace nf::ray::vulkan {

struct GpuMaterial {
    VkDescriptorSet descriptor = VK_NULL_HANDLE;
    std::array<TextureHandle, 5> textures; ///< The default handle where there is none.
    bool has_normal_map = false;
};

/// Owns all materials. Removed ones are kept as long as MeshStore keeps meshes.
class MaterialStore {
  public:
    [[nodiscard]] static Result<std::unique_ptr<MaterialStore>> create(const Device& device,
                                                                       TextureStore& textures);

    MaterialStore(const MaterialStore&) = delete;
    MaterialStore& operator=(const MaterialStore&) = delete;
    /// The GPU must be idle.
    ~MaterialStore();

    [[nodiscard]] Result<MaterialHandle> add(const MaterialTextures& textures);
    /// The default handle gives a material without pictures.
    [[nodiscard]] const GpuMaterial* find(MaterialHandle handle) const {
        return materials_.find(handle == MaterialHandle{} ? plain_ : handle);
    }
    [[nodiscard]] Status remove(MaterialHandle handle, std::uint64_t last_submitted_frame);
    void collect(std::uint64_t last_finished_frame);

    /// A single white point.
    [[nodiscard]] TextureHandle white() const { return white_; }
    /// Without the plain one.
    [[nodiscard]] std::size_t size() const { return materials_.size() - 1; }
    /// Pictures at bindings 0 to 4, in the order of MaterialTextures.
    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return layout_; }

  private:
    struct Retired {
        VkDescriptorSet descriptor;
        std::uint64_t last_frame;
    };

    MaterialStore(const Device& device, TextureStore& textures)
        : device_(device), textures_(textures) {}

    const Device& device_;
    TextureStore& textures_;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    TextureHandle white_; ///< Stands in for missing pictures.
    MaterialHandle plain_;
    HandlePool<GpuMaterial, MaterialTag> materials_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
