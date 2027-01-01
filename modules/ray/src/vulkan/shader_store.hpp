// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/ray/renderer.hpp"
#include "vulkan/shader_module.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace nf::ray::vulkan {

/// The shader of a material that was made from nodes, and the pipelines that use it. Passes
/// add theirs when they first need them.
struct GpuShader {
    GpuShader(const Device& owner, const ShaderOptions& wanted)
        : device(owner), options(wanted), colour(owner) {}
    GpuShader(const GpuShader&) = delete;
    GpuShader& operator=(const GpuShader&) = delete;
    /// The GPU must not use it any more.
    ~GpuShader() {
        for (const Made& made : pipelines) {
            device.vk().vkDestroyPipeline(device.handle(), made.pipeline, nullptr);
        }
        device.vk().vkDestroyPipeline(device.handle(), shadow_pipeline, nullptr);
    }

    struct Made {
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    [[nodiscard]] VkPipeline find(VkFormat format, VkSampleCountFlagBits samples) const {
        for (const Made& made : pipelines) {
            if (made.format == format && made.samples == samples) {
                return made.pipeline;
            }
        }
        return VK_NULL_HANDLE;
    }

    const Device& device;
    ShaderOptions options;
    ShaderModule colour;
    std::optional<ShaderModule> shadow; ///< Only if it can leave holes.
    std::optional<ShaderModule> vertex; ///< Only if it moves the surface. Otherwise the usual one.
    std::optional<ShaderModule> shadow_vertex;
    std::vector<Made> pipelines;
    VkPipeline shadow_pipeline = VK_NULL_HANDLE;
    std::uint32_t users = 0; ///< Materials that need it.
};

/// Owns these shaders. Removed ones are kept as long as MeshStore keeps meshes.
class ShaderStore {
  public:
    explicit ShaderStore(const Device& device) : device_(device) {}
    ShaderStore(const ShaderStore&) = delete;
    ShaderStore& operator=(const ShaderStore&) = delete;

    [[nodiscard]] Result<ShaderHandle> add(std::string_view code, const ShaderOptions& options);
    /// It stays where it is until it is removed.
    [[nodiscard]] GpuShader* find(ShaderHandle handle) const {
        const auto* shader = shaders_.find(handle);
        return shader != nullptr ? shader->get() : nullptr;
    }
    [[nodiscard]] Status remove(ShaderHandle handle, std::uint64_t last_submitted_frame);
    void collect(std::uint64_t last_finished_frame);

  private:
    struct Retired {
        std::unique_ptr<GpuShader> shader;
        std::uint64_t last_frame;
    };

    const Device& device_;
    HandlePool<std::unique_ptr<GpuShader>, ShaderTag> shaders_;
    std::vector<Retired> retired_;
};

} // namespace nf::ray::vulkan
