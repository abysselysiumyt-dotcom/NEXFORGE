// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/allocator.hpp"
#include "vulkan/atmosphere.hpp"
#include "vulkan/image_use.hpp"
#include "vulkan/mesh_pass.hpp"
#include "vulkan/profiler.hpp"
#include "vulkan/scene_buffers.hpp"
#include "vulkan/uploader.hpp"

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace nf::ray::vulkan {

/// Paints the sky, the clouds and the shadows of the sun into images, which the shaders of
/// objects and of the background then read. All pictures of a frame share these images, one
/// after the other. They are only made when something needs them.
class Environment {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Environment>>
    create(const Device& device, const Uploader& uploader, const SceneBuffers& scene,
           const MaterialStore& materials);

    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;
    /// The GPU must be idle.
    ~Environment();

    struct Needs {
        bool sky = false;
        bool shadows = false;
        /// The size of the largest clouds, from cloud_size(). Zero without any.
        VkExtent2D clouds{};
        /// The largest picture with a material that looks at what is behind it.
        VkExtent2D behind{};
        bool water = false; ///< Needs the depth of that picture as well.
    };
    /// Makes the images that are still missing. Waits for the GPU if it has to.
    [[nodiscard]] Status prepare(const Needs& needs);
    /// Makes what is needed for the shadows of these, after prepare().
    [[nodiscard]] Status prepare_shadows(std::span<const Batch> batches);
    /// Makes the background pass for images like this.
    [[nodiscard]] Status prepare_background(VkFormat format, VkSampleCountFlagBits samples);

    /// With how many pixels the clouds of a picture are painted.
    [[nodiscard]] VkExtent2D cloud_size(VkExtent2D picture, float detail) const;
    /// How much of the cloud image clouds of this size use.
    [[nodiscard]] Vec2 cloud_part(VkExtent2D size) const;
    /// The width of the picture of one Cascade.
    [[nodiscard]] std::uint32_t shadow_resolution() const { return shadow_size_ / 2; }

    struct Job {
        VkDescriptorSet scene = VK_NULL_HANDLE;
        std::uint32_t view = 0;
        const ViewData* data = nullptr;
        VkExtent2D extent{};
        VkExtent2D clouds{}; ///< From cloud_size().
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        /// For each cascade. Null: no shadows.
        const std::array<std::vector<Batch>, cascade_count>* shadows = nullptr;
    };
    /// Call before rendering the picture. Sky and clouds that did not change are kept.
    void record(VkCommandBuffer commands, const Job& job, Profiler& profiler);
    /// Fills everything that is still empty. Call while rendering, after the objects.
    void record_background(VkCommandBuffer commands, VkFormat format, const Job& job) const;
    /// Paint everything anew next time.
    void forget() {
        painted_sky_.reset();
        painted_clouds_.reset();
    }

    /// Keeps a copy of a picture, with blurred ones of smaller sizes, for materials that look at
    /// it. It must be readable. It is in the state for drawing before and afterwards.
    void copy_behind(VkCommandBuffer commands, VkImage picture, VkExtent2D extent) const;
    /// The same for its depth, for water. `use` is what the depth is used for before and after.
    void copy_depth(VkCommandBuffer commands, VkImage depth, VkImageView view, VkExtent2D extent,
                    VkSampleCountFlagBits samples, ImageUse use) const;
    /// For ViewData::behind.
    [[nodiscard]] Vec4 behind_part(VkExtent2D extent) const;

    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return set_layout_; }
    [[nodiscard]] VkDescriptorSet descriptor() const { return set_; }

  private:
    struct Background {
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    [[nodiscard]] const Background* find_background(VkFormat format,
                                                    VkSampleCountFlagBits samples) const;

    Environment(const Device& device, const Uploader& uploader)
        : device_(device), uploader_(uploader) {}
    [[nodiscard]] Status create_layouts(const SceneBuffers& scene, const MaterialStore& materials);
    [[nodiscard]] Status create_samplers();
    [[nodiscard]] Status create_images(VkExtent2D sky, std::uint32_t noise, std::uint32_t shadow,
                                       VkExtent2D clouds, VkExtent2D behind, VkExtent2D depth);
    [[nodiscard]] Status create_shadow_pipelines();
    /// Without a fragment shader, it leaves no holes.
    [[nodiscard]] Result<VkPipeline>
    shadow_pipeline(std::span<const std::uint32_t> vertex, const ShaderModule* fragment,
                    const ShaderModule* own_vertex = nullptr) const;
    [[nodiscard]] Status paint_noise();
    void write_descriptors() const;
    [[nodiscard]] Result<VkPipeline>
    fullscreen_pipeline(std::span<const std::uint32_t> fragment, VkFormat format, bool background,
                        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT) const;
    /// Draws one triangle over the area.
    void record_fullscreen(VkCommandBuffer commands, VkPipeline pipeline, VkImageView target,
                           VkExtent2D area, const Job& job) const;
    void record_sky(VkCommandBuffer commands, const Job& job) const;
    void record_shadows(VkCommandBuffer commands, const Job& job, Profiler& profiler) const;

    const Device& device_;
    const Uploader& uploader_;
    bool slow_ = false; ///< No real GPU, so use smaller images.

    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkSampler sky_sampler_ = VK_NULL_HANDLE;
    VkSampler repeat_sampler_ = VK_NULL_HANDLE;
    VkSampler clamp_sampler_ = VK_NULL_HANDLE;
    VkSampler shadow_sampler_ = VK_NULL_HANDLE;
    VkSampler exact_sampler_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;        ///< Scene and environment.
    VkPipelineLayout shadow_layout_ = VK_NULL_HANDLE; ///< Scene and material.
    VkPipeline sky_pipeline_ = VK_NULL_HANDLE;
    VkPipeline cloud_pipeline_ = VK_NULL_HANDLE;
    VkPipeline shadow_pipeline_ = VK_NULL_HANDLE;
    VkPipeline cutout_pipeline_ = VK_NULL_HANDLE;
    std::vector<Background> backgrounds_;

    // One point each until they are needed, because a descriptor may not be empty.
    std::optional<GpuImage> sky_;
    VkImageView sky_target_ = VK_NULL_HANDLE; ///< The largest level only.
    std::uint32_t sky_levels_ = 1;
    std::optional<GpuImage> noise_;
    std::optional<GpuImage> shadow_;
    std::uint32_t shadow_size_ = 1;
    std::optional<GpuImage> clouds_;
    std::optional<GpuImage> behind_;
    std::uint32_t behind_levels_ = 1;
    std::optional<GpuImage> behind_depth_;

    /// What the images show now. The clouds are painted more often than the sky.
    std::optional<ViewData> painted_sky_;
    std::optional<ViewData> painted_clouds_;
    VkExtent2D painted_extent_{};
};

} // namespace nf::ray::vulkan
