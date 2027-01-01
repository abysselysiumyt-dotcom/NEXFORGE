// SPDX-License-Identifier: Apache-2.0
#include "nexforge/ray/renderer.hpp"

#include "nexforge/core/assert.hpp"
#include "nexforge/core/log.hpp"
#include "vulkan/allocator.hpp"
#include "vulkan/device.hpp"
#include "vulkan/environment.hpp"
#include "vulkan/grid_pass.hpp"
#include "vulkan/image_use.hpp"
#include "vulkan/instance.hpp"
#include "vulkan/material_store.hpp"
#include "vulkan/mesh_pass.hpp"
#include "vulkan/mesh_store.hpp"
#include "vulkan/particle_data.hpp"
#include "vulkan/particle_pass.hpp"
#include "vulkan/particle_schedule.hpp"
#include "vulkan/profiler.hpp"
#include "vulkan/readback.hpp"
#include "vulkan/scene_buffers.hpp"
#include "vulkan/shader_store.hpp"
#include "vulkan/skin_pass.hpp"
#include "vulkan/swapchain.hpp"
#include "vulkan/texture_store.hpp"
#include "vulkan/ui_pass.hpp"
#include "vulkan/uploader.hpp"
#include "vulkan/water_pass.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace nf::ray {
namespace {

using namespace vulkan;

using Clock = std::chrono::steady_clock;

float milliseconds_since(Clock::time_point start) {
    return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

constexpr VkFormat offscreen_format = texture_format;
constexpr std::uint64_t no_timeout = std::numeric_limits<std::uint64_t>::max();

/// Resources one in-flight frame uses. Reused once its fence is signalled.
struct Frame {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkSemaphore image_acquired = VK_NULL_HANDLE;
    VkFence finished = VK_NULL_HANDLE;
    std::uint64_t number = 0; ///< Which frame the fence belongs to, counted from 1.
    float prepare_time = 0.0F;
    float wait_time = 0.0F;
};

/// What the current frame draws into.
struct Target {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
};

/// One picture to draw: the main one or an offscreen view.
struct Picture {
    Target target;
    const GpuImage* samples = nullptr; ///< Drawn to instead of the target, which gets the average.
    VkImage depth = VK_NULL_HANDLE;
    VkImageView depth_view = VK_NULL_HANDLE;
    ImageUse previous_use = use::nothing; ///< By an earlier frame.
    Colour clear_colour;
    const Mat4* view_projection = nullptr;
    std::vector<ResolvedDraw> draws;
    const std::optional<Lighting>* lighting = nullptr;
    VkExtent2D extent{};
    VkExtent2D clouds{};     ///< How large they are painted.
    bool background = false; ///< Something other than the clear colour is behind it all.
    ViewData view;
    std::optional<std::array<Cascade, cascade_count>> cascades;
    std::uint32_t view_index = 0; ///< Of its data in the SceneBuffers.
    DrawLists lists;
    std::span<const ParticleEmitter> particles;
    std::vector<ParticleDraw> particle_draws;
    float time = 0.0F;   ///< For materials.
    bool behind = false; ///< One of them, or water, looks at what is behind it.
    bool glass = false;  ///< One of them does.
    std::span<const Water> waters;
    std::vector<WaterDraw> water_draws;
    std::optional<Vec3> grid_eye;
    float grid_line_width = 1.0F;
    const UiDrawData* ui = nullptr;
};

/// What the shaders read about an object.
ObjectData object_data(const ResolvedDraw& draw, std::size_t first_value) {
    const DrawItem& item = *draw.item;
    const ray::Surface& surface = item.surface;
    const auto normals = normal_matrix(item.transform);
    ObjectData object;
    object.world_from_object = item.transform;
    for (std::size_t i = 0; i < normals.size(); ++i) {
        object.normal_columns.at(i) = {normals.at(i).x, normals.at(i).y, normals.at(i).z, 0.0F};
    }
    object.normal_columns[0].w = item.lit ? 1.0F : 0.0F;
    object.colour = {item.colour.x, item.colour.y, item.colour.z, surface.alpha_cutoff};
    object.emission = {surface.emission.x, surface.emission.y, surface.emission.z,
                       static_cast<float>(first_value)};
    object.surface = {surface.metallic, surface.roughness,
                      draw.material->has_normal_map ? surface.normal_strength : 0.0F,
                      surface.occlusion_strength};
    return object;
}

/// Adds what this picture shows of the emitters, the farthest first.
void add_particles(Picture& picture, ParticleData& all, const TextureStore& textures,
                   TextureHandle white, std::uint32_t most_points, bool slow) {
    struct Shown {
        const ParticleEmitter* emitter;
        std::vector<ParticleRow> rows;
        std::uint32_t for_each = 1;
        float distance = 0.0F;
    };
    const Vec3 eye{picture.view.eye.x, picture.view.eye.y, picture.view.eye.z};
    const auto additive = [](const ParticleEmitter& emitter) {
        return emitter.sprite ? emitter.sprite->additive : emitter.trail->additive;
    };
    std::vector<Shown> shown;
    for (const ParticleEmitter& emitter : picture.particles) {
        if (!emitter.sprite && !emitter.trail) {
            continue;
        }
        Shown one{&emitter, {}};
        Ball reach = reach_of(emitter);
        Mat4 place = emitter.transform;
        if (const auto& source = emitter.source) {
            if (source->emitter >= picture.particles.size()) {
                continue;
            }
            const ParticleEmitter& other = picture.particles[source->emitter];
            if (other.source || &other == &emitter) {
                continue;
            }
            const float life = longest_life(other);
            one.rows = schedule(other, life + longest_life(emitter));
            const float count = source->along ? std::ceil(source->count * life) : source->count;
            one.for_each = static_cast<std::uint32_t>(std::clamp(count, 0.0F, 100000.0F));
            if (one.for_each == 0) {
                continue;
            }
            // The newest ones, if there are too many.
            std::uint32_t left = max_particles / one.for_each;
            for (ParticleRow& row : one.rows) {
                row.count = std::min(row.count, left);
                left -= row.count;
            }
            const Ball from = reach_of(other);
            reach = {from.centre, from.radius + reach.radius};
            place = other.transform;
        } else {
            one.rows = schedule(emitter, longest_life(emitter));
        }
        if (count_of(one.rows) == 0 || !in_view(*picture.view_projection, reach)) {
            continue;
        }
        one.distance = length(transform_point(place, {}) - eye);
        shown.push_back(std::move(one));
    }
    std::ranges::stable_sort(shown, [&](const Shown& a, const Shown& b) {
        // At about the same place, what covers goes behind what glows.
        const float first = std::round(a.distance);
        const float second = std::round(b.distance);
        return first != second ? first > second : additive(*a.emitter) < additive(*b.emitter);
    });
    std::unordered_map<std::uint32_t, std::uint32_t> sources;
    for (const Shown& one : shown) {
        const ParticleEmitter& emitter = *one.emitter;
        const std::uint32_t instances = count_of(one.rows) * one.for_each;
        const std::uint32_t each = points_per_particle + (emitter.trail ? trail_points : 0);
        if (std::uint64_t{all.points} + std::uint64_t{instances} * each > most_points) {
            continue;
        }
        std::uint32_t source = 0;
        if (emitter.source) {
            const auto [known, is_new] = sources.try_emplace(emitter.source->emitter, 0);
            if (is_new) {
                known->second = all.add(picture.particles[emitter.source->emitter], {}, 1, 0, slow);
            }
            source = known->second + 1;
        }
        const std::uint32_t number = all.add(emitter, one.rows, one.for_each, source, slow);
        const GpuTexture* plain = textures.find(white);
        if (emitter.trail) {
            picture.particle_draws.push_back({number, instances, plain->descriptor, true});
        }
        if (emitter.sprite) {
            const GpuTexture* own = textures.find(emitter.sprite->picture);
            picture.particle_draws.push_back(
                {number, instances, (own != nullptr ? own : plain)->descriptor, false});
            if (own == nullptr && emitter.sprite->look == ParticleLook::Picture) {
                all.emitters[number].look[0] = static_cast<std::uint32_t>(ParticleLook::Glow);
            }
        }
    }
}

/// Adds the water of this picture, the farthest first.
void add_waters(Picture& picture, std::vector<WaterData>& all, std::vector<Vec4>& ripples,
                bool slow) {
    std::vector<const Water*> shown;
    for (const Water& water : picture.waters) {
        if (water.endless || water.half_size.x * water.half_size.y > 0.0F) {
            shown.push_back(&water);
        }
    }
    const Vec3 eye{picture.view.eye.x, picture.view.eye.y, picture.view.eye.z};
    std::ranges::stable_sort(shown, [&](const Water* a, const Water* b) {
        return a->endless != b->endless ? a->endless
                                        : length(a->centre - eye) > length(b->centre - eye);
    });
    for (const Water* water : shown) {
        WaterData data = water_data(*water, picture.view.eye, slow);
        if (data.counts[2] > 0) {
            data.ripple_first = static_cast<std::uint32_t>(ripples.size());
            ripples.insert(ripples.end(), water->ripples.begin(), water->ripples.end());
        }
        picture.water_draws.push_back(
            {static_cast<std::uint32_t>(all.size()), data.counts[0], water->endless});
        all.push_back(data);
    }
}

} // namespace

class Renderer::Impl {
  public:
    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl();

    [[nodiscard]] Status initialise(const RendererDesc& desc);
    /// `capture` may be null. If it is not, it receives the frame's pixels.
    [[nodiscard]] Result<FrameOutcome> render(const FrameInput& input,
                                              std::optional<Image>* capture);

    [[nodiscard]] Result<MeshHandle> create_mesh(const geometry::MeshData& data) {
        return meshes_->add(data);
    }
    [[nodiscard]] Result<MeshHandle> create_mesh(const geometry::MeshData& data,
                                                 std::span<const geometry::PointWeights> weights) {
        return meshes_->add(data, weights);
    }
    [[nodiscard]] Status set_pose(MeshHandle mesh, std::span<const Mat4> bones,
                                  std::optional<std::uint32_t> shown_bone) {
        return meshes_->set_pose(mesh, bones, shown_bone);
    }
    [[nodiscard]] Status set_weights(MeshHandle mesh,
                                     std::span<const geometry::PointWeights> weights) {
        return meshes_->set_weights(mesh, weights, submitted_frames_);
    }
    [[nodiscard]] Status destroy_mesh(MeshHandle mesh) {
        return meshes_->remove(mesh, submitted_frames_);
    }
    [[nodiscard]] Result<TextureHandle> create_texture(const Image& image,
                                                       const TextureOptions& options) {
        return textures_->add(image, options);
    }
    [[nodiscard]] Result<MaterialHandle> create_material(const MaterialTextures& textures) {
        return materials_->add(textures);
    }
    [[nodiscard]] Result<MaterialHandle> create_material(const ProgrammedMaterial& material) {
        return materials_->add(material);
    }
    [[nodiscard]] Status set_values(MaterialHandle material, std::span<const Vec4> values) {
        return materials_->set_values(material, values);
    }
    [[nodiscard]] Result<ShaderHandle> create_shader(std::string_view code,
                                                     const ShaderOptions& options) {
        return shaders_->add(code, options);
    }
    [[nodiscard]] Status destroy_shader(ShaderHandle shader) {
        return shaders_->remove(shader, submitted_frames_);
    }
    [[nodiscard]] Status destroy_material(MaterialHandle material) {
        return materials_->remove(material, submitted_frames_);
    }
    [[nodiscard]] Result<TextureHandle> create_render_texture(Extent extent, bool smooth_edges) {
        if (smooth_edges) {
            NF_RETURN_IF_ERROR(prepare_passes(texture_format, smooth_samples));
        }
        return textures_->add_render_target({extent.width, extent.height}, smooth_edges);
    }
    [[nodiscard]] Status destroy_texture(TextureHandle texture) {
        return textures_->remove(texture, submitted_frames_);
    }

    [[nodiscard]] const GpuInfo& gpu() const { return device_->gpu().info; }
    [[nodiscard]] RendererStats stats() const;
    [[nodiscard]] const std::optional<FrameReport>& report() const { return report_; }

  private:
    [[nodiscard]] Status create_frames();
    /// Creates or resizes the swapchain or offscreen image if necessary.
    /// Returns false when there is nothing to draw to.
    [[nodiscard]] Result<bool> prepare_target(Extent extent);
    /// Returns false when the swapchain has to be rebuilt first.
    [[nodiscard]] Result<bool> acquire_image(const Frame& frame);
    [[nodiscard]] Target current_target() const;
    [[nodiscard]] Result<std::vector<ResolvedDraw>> resolve(std::span<const DrawItem> items) const;
    [[nodiscard]] Result<std::vector<Picture>>
    resolve_views(std::span<const OffscreenView> views) const;
    /// Fills in the sky, fog and shadows of a picture. Leaves its lights as the air lets them
    /// through.
    void prepare_sky(Picture& picture, const Lighting& lighting, std::span<LightData> lights) const;
    /// Makes the images that the skies and shadows of these pictures need.
    [[nodiscard]] Status prepare_environment(std::span<Picture* const> pictures);
    /// Collects what the shaders need to know about these pictures, and copies it to the GPU.
    [[nodiscard]] Status upload_scene(std::span<Picture* const> pictures);
    /// Makes sure that there are passes that draw to images like this.
    [[nodiscard]] Status prepare_passes(VkFormat format, VkSampleCountFlagBits samples);
    /// The same for the materials in these pictures, after upload_scene().
    [[nodiscard]] Status prepare_materials(std::span<Picture* const> pictures);
    void record_picture(VkCommandBuffer commands, const Picture& picture);
    [[nodiscard]] Status record(const Frame& frame, std::span<const Picture> views,
                                const Picture& main, const ReadbackBuffer* readback);
    [[nodiscard]] Status submit(const Frame& frame);
    [[nodiscard]] Status present();

    // Destroyed in reverse order, so each object outlives the ones that use it.
    std::unique_ptr<Instance> instance_;
    std::unique_ptr<vulkan::Surface> surface_;
    std::unique_ptr<Device> device_;
    std::unique_ptr<Uploader> uploader_;
    std::unique_ptr<SkinPass> skins_;
    std::unique_ptr<MeshStore> meshes_;
    std::unique_ptr<TextureStore> textures_;
    std::unique_ptr<ShaderStore> shaders_;
    std::unique_ptr<MaterialStore> materials_;
    std::unique_ptr<SceneBuffers> scene_;
    std::unique_ptr<ParticleSimulation> simulation_;
    ParticleData particle_data_; ///< Of the present frame.
    std::unique_ptr<Profiler> profiler_;
    std::unique_ptr<Environment> environment_;
    std::unique_ptr<Swapchain> swapchain_; // Only with a surface.
    std::optional<GpuImage> offscreen_;    // Only without one.
    std::optional<GpuImage> depth_;
    struct Passes {
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        std::unique_ptr<MeshPass> meshes;
        std::unique_ptr<GridPass> grid;
        std::unique_ptr<ParticlePass> particles;
        std::unique_ptr<WaterPass> water;
    };
    std::vector<Passes> passes_;
    std::unique_ptr<UiPass> ui_pass_;

    std::array<Frame, frames_in_flight> frames_{};
    std::size_t frame_index_ = 0;
    std::uint64_t submitted_frames_ = 0;
    std::uint32_t image_index_ = 0;
    Extent requested_extent_;
    bool target_outdated_ = true;
    bool vsync_ = true;
    RendererStats stats_;
    std::optional<FrameReport> report_;
};

Status Renderer::Impl::initialise(const RendererDesc& desc) {
    vsync_ = desc.vsync;

    InstanceDesc instance_desc{desc.application_name, {}, desc.validation};
    if (desc.surface != nullptr) {
        auto extensions = desc.surface->required_instance_extensions();
        if (!extensions) {
            return extensions.error();
        }
        instance_desc.extensions = std::move(extensions).value();
    }
    auto instance = Instance::create(instance_desc);
    if (!instance) {
        return instance.error();
    }
    instance_ = std::move(instance).value();

    if (desc.surface != nullptr) {
        auto surface = vulkan::Surface::create(*instance_, *desc.surface);
        if (!surface) {
            return surface.error();
        }
        surface_ = std::move(surface).value();
    }

    auto device =
        Device::create(*instance_, surface_ ? surface_->handle() : VK_NULL_HANDLE, desc.gpu_index);
    if (!device) {
        return device.error();
    }
    device_ = std::move(device).value();

    auto uploader = Uploader::create(*device_);
    if (!uploader) {
        return uploader.error();
    }
    uploader_ = std::move(uploader).value();
    auto skins = SkinPass::create(*device_);
    if (!skins) {
        return skins.error();
    }
    skins_ = std::move(skins).value();
    meshes_ = std::make_unique<MeshStore>(*device_, *uploader_, *skins_);
    auto textures = TextureStore::create(*device_, *uploader_);
    if (!textures) {
        return textures.error();
    }
    textures_ = std::move(textures).value();
    shaders_ = std::make_unique<ShaderStore>(*device_);
    auto materials = MaterialStore::create(*device_, *textures_, *shaders_);
    if (!materials) {
        return materials.error();
    }
    materials_ = std::move(materials).value();
    auto scene = SceneBuffers::create(*device_);
    if (!scene) {
        return scene.error();
    }
    scene_ = std::move(scene).value();
    auto simulation = ParticleSimulation::create(*device_, *scene_);
    if (!simulation) {
        return simulation.error();
    }
    simulation_ = std::move(simulation).value();
    auto profiler = Profiler::create(*device_);
    if (!profiler) {
        return profiler.error();
    }
    profiler_ = std::move(profiler).value();
    auto environment = Environment::create(*device_, *uploader_, *scene_, *materials_);
    if (!environment) {
        return environment.error();
    }
    environment_ = std::move(environment).value();
    // For offscreen views. Windows may need another one for their own format.
    NF_RETURN_IF_ERROR(prepare_passes(texture_format, VK_SAMPLE_COUNT_1_BIT));
    return create_frames();
}

Status Renderer::Impl::create_frames() {
    const VolkDeviceTable& vk = device_->vk();
    for (Frame& frame : frames_) {
        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_info.queueFamilyIndex = device_->gpu().queue_family;
        NF_RETURN_IF_ERROR(
            check(vk.vkCreateCommandPool(device_->handle(), &pool_info, nullptr, &frame.pool),
                  "vkCreateCommandPool"));

        VkCommandBufferAllocateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        buffer_info.commandPool = frame.pool;
        buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        buffer_info.commandBufferCount = 1;
        NF_RETURN_IF_ERROR(
            check(vk.vkAllocateCommandBuffers(device_->handle(), &buffer_info, &frame.commands),
                  "vkAllocateCommandBuffers"));

        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        NF_RETURN_IF_ERROR(check(vk.vkCreateSemaphore(device_->handle(), &semaphore_info, nullptr,
                                                      &frame.image_acquired),
                                 "vkCreateSemaphore"));

        // Starts signalled, because the first frame has nothing to wait for.
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        NF_RETURN_IF_ERROR(
            check(vk.vkCreateFence(device_->handle(), &fence_info, nullptr, &frame.finished),
                  "vkCreateFence"));
    }
    return {};
}

Renderer::Impl::~Impl() {
    if (!device_) {
        return;
    }
    if (const Status idle = device_->wait_idle(); !idle) {
        log::error("ray", idle.error());
    }
    const VolkDeviceTable& vk = device_->vk();
    for (const Frame& frame : frames_) {
        vk.vkDestroyFence(device_->handle(), frame.finished, nullptr);
        vk.vkDestroySemaphore(device_->handle(), frame.image_acquired, nullptr);
        vk.vkDestroyCommandPool(device_->handle(), frame.pool, nullptr);
    }
}

Result<bool> Renderer::Impl::prepare_target(Extent extent) {
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }
    const std::uint32_t max_size = device_->gpu().max_image_size;
    if (extent.width > max_size || extent.height > max_size) {
        return make_error(ErrorCode::InvalidArgument,
                          "Cannot render at {}x{}: this GPU's limit is {}x{}", extent.width,
                          extent.height, max_size, max_size);
    }
    const bool exists = swapchain_ != nullptr || offscreen_.has_value();
    if (exists && !target_outdated_ && extent == requested_extent_) {
        return true;
    }

    // If anything below fails, the next frame tries again.
    target_outdated_ = true;
    NF_RETURN_IF_ERROR(device_->wait_idle());
    if (surface_) {
        auto swapchain =
            Swapchain::create(*device_, surface_->handle(), extent, vsync_, swapchain_.get());
        if (!swapchain) {
            return swapchain.error();
        }
        if (!swapchain.value()) {
            return false;
        }
        swapchain_ = std::move(swapchain).value();
        image_index_ = 0; // The new swapchain may have fewer images.
    } else {
        offscreen_.reset();
        auto offscreen =
            GpuImage::create(*device_, {extent.width, extent.height}, offscreen_format,
                             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                             VK_IMAGE_ASPECT_COLOR_BIT);
        if (!offscreen) {
            return offscreen.error();
        }
        offscreen_ = std::move(offscreen).value();
    }
    const Target target = current_target();

    depth_.reset();
    auto depth = GpuImage::create(*device_, target.extent, depth_format,
                                  depth_usage(VK_SAMPLE_COUNT_1_BIT), VK_IMAGE_ASPECT_DEPTH_BIT);
    if (!depth) {
        return depth.error();
    }
    depth_ = std::move(depth).value();

    // The pixel format can change when a window moves to another monitor.
    NF_RETURN_IF_ERROR(prepare_passes(target.format, VK_SAMPLE_COUNT_1_BIT));
    if (!ui_pass_ || ui_pass_->colour_format() != target.format) {
        auto pass = UiPass::create(*device_, *textures_, target.format);
        if (!pass) {
            return pass.error();
        }
        ui_pass_ = std::move(pass).value();
    }

    if (exists) {
        ++stats_.target_rebuilds;
    }
    requested_extent_ = extent;
    target_outdated_ = false;
    return true;
}

Result<bool> Renderer::Impl::acquire_image(const Frame& frame) {
    if (!swapchain_) {
        return true;
    }
    const VkResult result =
        device_->vk().vkAcquireNextImageKHR(device_->handle(), swapchain_->handle(), no_timeout,
                                            frame.image_acquired, VK_NULL_HANDLE, &image_index_);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        target_outdated_ = true;
        return false;
    }
    if (result == VK_SUBOPTIMAL_KHR) {
        // The image is usable and its semaphore will be signalled, so finish
        // this frame and rebuild before the next one.
        target_outdated_ = true;
        return true;
    }
    NF_RETURN_IF_ERROR(check(result, "vkAcquireNextImageKHR"));
    return true;
}

Target Renderer::Impl::current_target() const {
    if (swapchain_) {
        const SwapchainImage& image = swapchain_->image(image_index_);
        return {image.image, image.view, swapchain_->format(), swapchain_->extent()};
    }
    return {offscreen_->handle(), offscreen_->view(), offscreen_format, offscreen_->extent()};
}

Result<std::vector<ResolvedDraw>> Renderer::Impl::resolve(std::span<const DrawItem> items) const {
    std::vector<ResolvedDraw> draws;
    draws.reserve(items.size());
    for (const DrawItem& item : items) {
        const GpuMesh* mesh = meshes_->find(item.mesh);
        if (mesh == nullptr) {
            return make_error(ErrorCode::NotFound,
                              "Draw item {} uses a mesh that does not exist or was destroyed",
                              draws.size());
        }
        const GpuMaterial* material = materials_->find(item.material);
        if (material == nullptr) {
            return make_error(ErrorCode::NotFound,
                              "Draw item {} uses a material that does not exist or was destroyed",
                              draws.size());
        }
        draws.push_back({mesh, material, &item});
    }
    return draws;
}

Result<std::vector<Picture>>
Renderer::Impl::resolve_views(std::span<const OffscreenView> views) const {
    std::vector<Picture> pictures;
    pictures.reserve(views.size());
    for (const OffscreenView& view : views) {
        const GpuTexture* texture = textures_->find(view.target);
        if (texture == nullptr || !texture->depth) {
            return make_error(ErrorCode::NotFound,
                              "Offscreen view {} needs a target from create_render_texture()",
                              pictures.size());
        }
        auto draws = resolve(view.draws);
        if (!draws) {
            return draws.error();
        }
        Picture& picture = pictures.emplace_back();
        const GpuImage& colour = texture->colour;
        picture.target = {colour.handle(), colour.view(), texture_format, colour.extent()};
        picture.extent = colour.extent();
        picture.samples = texture->samples ? &*texture->samples : nullptr;
        picture.depth = texture->depth->handle();
        picture.depth_view = texture->depth->view();
        // An earlier view or frame may have shown it or drawn to it.
        picture.previous_use = {VK_IMAGE_LAYOUT_UNDEFINED, use::sampling.stage | use::drawing.stage,
                                use::drawing.access};
        picture.clear_colour = view.clear_colour;
        picture.view_projection = &view.view_projection;
        picture.draws = std::move(draws).value();
        picture.lighting = &view.lighting;
        picture.particles = view.particles;
        picture.waters = view.waters;
        picture.time = view.time;
        picture.grid_eye = view.grid_eye;
        picture.grid_line_width = view.grid_line_width;
    }
    return pictures;
}

void Renderer::Impl::prepare_sky(Picture& picture, const Lighting& lighting,
                                 std::span<LightData> lights) const {
    ViewData& view = picture.view;
    const auto camera = camera_rays(*picture.view_projection);
    if (camera) {
        view.rays = {Vec4{camera->right.x, camera->right.y, camera->right.z, 0.0F},
                     Vec4{camera->down.x, camera->down.y, camera->down.z, 0.0F},
                     Vec4{camera->forward.x, camera->forward.y, camera->forward.z, 0.0F}};
    }
    const auto directional = [&](std::optional<std::size_t> index) {
        return index && *index < lights.size() &&
               lighting.lights[*index].type == Light::Type::Directional;
    };
    const auto light_towards = [](const LightData& light) {
        const Vec3 to{light.position.x, light.position.y, light.position.z};
        return length(to) > 0.0F ? normalise(to) : Vec3{0.0F, 1.0F, 0.0F};
    };
    const auto brightness = [](const LightData& light) {
        return light.strength.x + light.strength.y + light.strength.z;
    };
    view.fog.z = 1.0F; // Night, unless there is a sun.
    if (lighting.sky) {
        const Sky& sky = *lighting.sky;
        view.sun_light.w = 1.0F;
        view.moon_light.w = sky.brightness;
        view.sun_colour.w = sky.stars;
        if (directional(sky.sun)) {
            LightData& sun = lights[*sky.sun];
            const Vec3 to = light_towards(sun);
            const Vec3 left = light_through_air(to.y);
            view.sun_direction = {to.x, to.y, to.z, 1.0F};
            view.sun_light = {sun.strength.x, sun.strength.y, sun.strength.z, 1.0F};
            sun.strength = {sun.strength.x * left.x, sun.strength.y * left.y,
                            sun.strength.z * left.z, 0.0F};
            view.sun_colour = {sun.strength.x, sun.strength.y, sun.strength.z, sky.stars};
            view.fog.z = night(to.y);
        }
        if (directional(sky.moon)) {
            LightData& moon = lights[*sky.moon];
            const Vec3 to = light_towards(moon);
            // By day nobody notices its light. The sky shader needs a little for its colour.
            const Vec3 left = light_through_air(to.y) * view.fog.z;
            const float shown = std::max(view.fog.z, 0.01F);
            view.moon_direction = {to.x, to.y, to.z, 1.0F};
            view.moon_light = {moon.strength.x * shown, moon.strength.y * shown,
                               moon.strength.z * shown, sky.brightness};
            moon.strength = {moon.strength.x * left.x, moon.strength.y * left.y,
                             moon.strength.z * left.z, 0.0F};
            view.moon_colour = moon.strength;
        }
        if (sky.clouds && sky.clouds->coverage > 0.0F && sky.clouds->density > 0.0F &&
            sky.clouds->thickness > 0.0F && camera) {
            const Clouds& clouds = *sky.clouds;
            constexpr float km = 0.001F;
            const float covered = std::min(clouds.coverage, 1.0F);
            // The noise covers more than half of the sky at a half, so this evens it out.
            view.clouds = {covered * (0.45F + 0.55F * covered), clouds.density,
                           std::max(clouds.height, 50.0F) * km, clouds.thickness * km};
            view.cloud_picture.x = clouds.drift.x * km;
            view.cloud_picture.y = clouds.drift.y * km;
            view.fog.w = std::clamp(clouds.shadows, 0.0F, 1.0F);
            // Little of the sun gets through an overcast sky.
            const float overcast =
                std::clamp((covered - 0.65F) / 0.35F, 0.0F, 1.0F) * std::min(clouds.density, 1.0F);
            for (const auto index : {sky.sun, sky.moon}) {
                if (directional(index)) {
                    Vec4& strength = lights[*index].strength;
                    const float left = 1.0F - 0.85F * overcast * (1.0F - view.fog.w);
                    strength = {strength.x * left, strength.y * left, strength.z * left, 0.0F};
                }
            }
        }
    }
    if (lighting.fog && lighting.fog->density > 0.0F && camera) {
        const Fog& fog = *lighting.fog;
        view.fog.x = fog.density;
        view.fog.y = std::max(fog.falloff, 0.0F);
        view.fog_colour = {fog.colour.x, fog.colour.y, fog.colour.z, 0.0F};
    }
    picture.background = view.sun_light.w > 0.5F || view.fog.x > 0.0F;

    // The strongest light that is allowed to throws shadows.
    constexpr std::uint32_t none = 0xFFFFFFFFU;
    view.lights[2] = none;
    float strongest = 0.0F;
    for (std::size_t i = 0; i < lights.size() && camera; ++i) {
        if (lighting.lights[i].shadows && directional(i) && brightness(lights[i]) > strongest) {
            strongest = brightness(lights[i]);
            view.lights[2] = view.lights[0] + static_cast<std::uint32_t>(i);
            picture.cascades =
                make_cascades(*camera, light_towards(lights[i]), environment_->shadow_resolution());
        }
    }
}

Status Renderer::Impl::prepare_environment(std::span<Picture* const> pictures) {
    Environment::Needs needs;
    for (Picture* picture : pictures) {
        picture->glass = std::ranges::any_of(picture->draws, [](const ResolvedDraw& draw) {
            return draw.material->program != nullptr && draw.material->program->options.behind;
        });
        picture->behind = picture->glass || !picture->waters.empty();
        needs.water |= !picture->waters.empty();
        if (picture->behind) {
            needs.behind = {std::max(needs.behind.width, picture->extent.width),
                            std::max(needs.behind.height, picture->extent.height)};
        }
        const Lighting* lighting = *picture->lighting ? &**picture->lighting : nullptr;
        if (lighting == nullptr) {
            continue;
        }
        needs.sky |= lighting->sky.has_value();
        if (lighting->sky && lighting->sky->clouds) {
            picture->clouds =
                environment_->cloud_size(picture->extent, lighting->sky->clouds->detail);
            needs.clouds = {std::max(needs.clouds.width, picture->clouds.width),
                            std::max(needs.clouds.height, picture->clouds.height)};
        }
        needs.shadows |= std::ranges::any_of(lighting->lights, &Light::shadows);
    }
    return environment_->prepare(needs);
}

Status Renderer::Impl::upload_scene(std::span<Picture* const> pictures) {
    // For pictures without lighting of their own: a sun from the front left.
    static const Light preview{
        Light::Type::Directional, {}, normalise(Vec3{0.40F, -0.80F, -0.45F}), {0.9F, 0.9F, 0.9F}};
    static const Lighting preview_lighting{{&preview, 1}};

    std::vector<ViewData> views;
    DrawListBuilder builder;
    particle_data_ = {};
    std::vector<WaterData> waters;
    std::vector<Vec4> ripples;
    std::vector<LightData> lights;
    for (Picture* picture : pictures) {
        picture->view_index = static_cast<std::uint32_t>(views.size());
        const Lighting& lighting = *picture->lighting ? **picture->lighting : preview_lighting;
        ViewData& view = picture->view;
        view = {};
        view.clip_from_world = *picture->view_projection;
        view.eye = eye_from(view.clip_from_world);
        const Vec3 above = lighting.ambient_sky;
        const Vec3 below = lighting.ambient_ground;
        view.sky = {above.x, above.y, above.z, lighting.exposure};
        view.ground = {below.x, below.y, below.z, picture->time};
        const Colour& clear = picture->clear_colour;
        view.background = {clear.r, clear.g, clear.b, clear.a};
        view.lights = {static_cast<std::uint32_t>(lights.size()),
                       static_cast<std::uint32_t>(lighting.lights.size()), 0, 0};
        for (const Light& light : lighting.lights) {
            const bool point = light.type == Light::Type::Point;
            const Vec3 place = point ? light.position : -light.direction;
            lights.push_back({{place.x, place.y, place.z, point ? 1.0F : 0.0F},
                              {light.strength.x, light.strength.y, light.strength.z, 0.0F}});
        }
        prepare_sky(*picture, lighting, std::span(lights).subspan(view.lights[0]));
        if (view.clouds.y > 0.0F) {
            const Vec2 part = environment_->cloud_part(picture->clouds);
            view.cloud_picture.z = part.x;
            view.cloud_picture.w = part.y;
        }
        if (picture->cascades) {
            for (std::size_t i = 0; i < cascade_count; ++i) {
                view.shadow_from_world.at(i) = picture->cascades->at(i).shadow_from_world;
            }
            const auto& cascades = *picture->cascades;
            view.shadow_texels = {cascades[0].texel, cascades[1].texel, cascades[2].texel,
                                  cascades[3].texel};
        }
        if (picture->behind) {
            view.behind = environment_->behind_part(picture->extent);
        }
        views.push_back(view);
        add_particles(*picture, particle_data_, *textures_, materials_->white(),
                      simulation_->most_points(), device_->gpu().info.type == GpuType::Software);
        add_waters(*picture, waters, ripples, device_->gpu().info.type == GpuType::Software);
        picture->lists = builder.add(picture->draws, *picture->view_projection,
                                     picture->cascades ? &*picture->cascades : nullptr);
    }
    std::vector<ObjectData> objects;
    objects.reserve(builder.objects().size());
    // Each material hands over its numbers once, for all objects that have it.
    std::vector<Vec4> values;
    std::unordered_map<const GpuMaterial*, std::size_t> places;
    for (const ResolvedDraw* draw : builder.objects()) {
        std::size_t first = 0;
        if (draw->material->program != nullptr) {
            const auto [place, is_new] = places.try_emplace(draw->material, values.size());
            if (is_new) {
                const std::vector<Vec4>& own = draw->material->values;
                values.insert(values.end(), own.begin(), own.end());
            }
            first = place->second;
        }
        objects.push_back(object_data(*draw, first));
    }
    NF_RETURN_IF_ERROR(simulation_->prepare(frame_index_, particle_data_.points));
    return scene_->upload(frame_index_, views, objects, lights, builder.numbers(),
                          particle_data_.emitters, values, waters, ripples, particle_data_.values);
}

Status Renderer::Impl::prepare_materials(std::span<Picture* const> pictures) {
    for (const Picture* picture : pictures) {
        const auto samples = picture->samples != nullptr ? smooth_samples : VK_SAMPLE_COUNT_1_BIT;
        for (const Passes& passes : passes_) {
            if (passes.format == picture->target.format && passes.samples == samples) {
                NF_RETURN_IF_ERROR(passes.meshes->prepare(picture->lists.visible));
                NF_RETURN_IF_ERROR(passes.meshes->prepare(picture->lists.transparent));
            }
        }
        for (const std::vector<Batch>& shadows : picture->lists.shadows) {
            NF_RETURN_IF_ERROR(environment_->prepare_shadows(shadows));
        }
    }
    return {};
}

Status Renderer::Impl::prepare_passes(VkFormat format, VkSampleCountFlagBits samples) {
    NF_RETURN_IF_ERROR(environment_->prepare_background(format, samples));
    for (const Passes& passes : passes_) {
        if (passes.format == format && passes.samples == samples) {
            return {};
        }
    }
    auto meshes = MeshPass::create(*device_, *scene_, *materials_,
                                   environment_->descriptor_layout(), format, samples);
    if (!meshes) {
        return meshes.error();
    }
    auto grid = GridPass::create(*device_, format, samples);
    if (!grid) {
        return grid.error();
    }
    auto particles =
        ParticlePass::create(*device_, *scene_, environment_->descriptor_layout(),
                             textures_->descriptor_layout(), *simulation_, format, samples);
    if (!particles) {
        return particles.error();
    }
    auto water =
        WaterPass::create(*device_, *scene_, environment_->descriptor_layout(), format, samples);
    if (!water) {
        return water.error();
    }
    passes_.push_back({format, samples, std::move(meshes).value(), std::move(grid).value(),
                       std::move(particles).value(), std::move(water).value()});
    return {};
}

void Renderer::Impl::record_picture(VkCommandBuffer commands, const Picture& picture) {
    const VolkDeviceTable& vk = device_->vk();
    const Environment::Job job{scene_->descriptor(frame_index_),
                               picture.view_index,
                               &picture.view,
                               picture.extent,
                               picture.clouds,
                               picture.samples != nullptr ? smooth_samples : VK_SAMPLE_COUNT_1_BIT,
                               picture.cascades ? &picture.lists.shadows : nullptr};
    environment_->record(commands, job, *profiler_);
    transition(vk, commands, picture.target.image, picture.previous_use, use::drawing);
    // An image of a window may still be on the screen. Waiting for that is not work.
    profiler_->mark(commands, std::nullopt);

    // All frames share one depth image per target, so this also waits for the
    // previous frame to finish with it.
    constexpr VkPipelineStageFlags2 depth_stages =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags2 depth_write = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    constexpr ImageUse previous_depth{VK_IMAGE_LAYOUT_UNDEFINED, depth_stages, depth_write};
    constexpr ImageUse testing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, depth_stages,
                               depth_write | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT};
    transition(vk, commands, picture.depth, previous_depth, testing, VK_IMAGE_ASPECT_DEPTH_BIT);

    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = picture.target.view;
    attachment.imageLayout = use::drawing.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (picture.samples != nullptr) {
        // As with depth, all frames share it.
        constexpr ImageUse previous{VK_IMAGE_LAYOUT_UNDEFINED, use::drawing.stage,
                                    use::drawing.access};
        transition(vk, commands, picture.samples->handle(), previous, use::drawing);
        attachment.imageView = picture.samples->view();
        attachment.storeOp =
            picture.behind ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        attachment.resolveImageView = picture.target.view;
        attachment.resolveImageLayout = use::drawing.layout;
    }
    const Colour clear_colour = picture.clear_colour;
    attachment.clearValue.color = {
        {clear_colour.r, clear_colour.g, clear_colour.b, clear_colour.a}};
    VkRenderingAttachmentInfo depth_attachment{};
    depth_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depth_attachment.imageView = picture.depth_view;
    depth_attachment.imageLayout = testing.layout;
    depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth_attachment.storeOp =
        picture.behind ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_attachment.clearValue.depthStencil = {0.0F, 0}; // Infinitely far away.
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea = {{0, 0}, picture.target.extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &attachment;
    rendering.pDepthAttachment = &depth_attachment;

    vk.vkCmdBeginRendering(commands, &rendering);
    const auto passes = std::ranges::find_if(passes_, [&](const Passes& candidate) {
        return candidate.format == picture.target.format && candidate.samples == job.samples;
    });
    NF_VERIFY(passes != passes_.end(), "passes are made together with the images they draw to");
    passes->meshes->record(commands, picture.target.extent, scene_->descriptor(frame_index_),
                           environment_->descriptor(), picture.view_index, picture.lists.visible,
                           *profiler_);
    profiler_->mark(commands, GpuPart::Objects);
    if (picture.background) {
        environment_->record_background(commands, picture.target.format, job);
    }
    const auto draw_grid = [&] {
        passes->grid->record(commands, *picture.view_projection, *picture.grid_eye,
                             picture.grid_line_width);
    };
    if (picture.grid_eye && picture.water_draws.empty()) {
        draw_grid();
    }
    // An image of a window that cannot be read keeps glass and water empty. We know of no such
    // computer.
    const bool can_copy = !swapchain_ || picture.ui == nullptr || swapchain_->can_capture();
    const auto copy_behind = [&](bool with_depth) {
        vk.vkCmdEndRendering(commands);
        environment_->copy_behind(commands, picture.target.image, picture.target.extent);
        if (picture.samples != nullptr) {
            transition(vk, commands, picture.samples->handle(), use::drawing, use::redrawing);
        }
        if (with_depth) {
            environment_->copy_depth(commands, picture.depth, picture.depth_view,
                                     picture.target.extent, job.samples, testing);
        } else {
            transition(vk, commands, picture.depth, testing, testing, VK_IMAGE_ASPECT_DEPTH_BIT);
        }
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vk.vkCmdBeginRendering(commands, &rendering);
    };
    if (!picture.water_draws.empty() && can_copy) {
        profiler_->mark(commands, GpuPart::Background);
        copy_behind(true);
        passes->water->record(commands, scene_->descriptor(frame_index_),
                              environment_->descriptor(), picture.view_index, picture.water_draws,
                              *profiler_);
        profiler_->mark(commands, GpuPart::Water);
    }
    if (picture.grid_eye && !picture.water_draws.empty()) {
        draw_grid(); // Or else one would see it in the water, and mirrored by it.
    }
    if (!picture.lists.transparent.empty()) {
        profiler_->mark(commands, GpuPart::Background);
        if (picture.glass && can_copy) {
            copy_behind(false);
        }
        passes->meshes->record(commands, picture.target.extent, scene_->descriptor(frame_index_),
                               environment_->descriptor(), picture.view_index,
                               picture.lists.transparent, *profiler_);
        profiler_->mark(commands, GpuPart::Objects);
    }
    if (!picture.particle_draws.empty()) {
        profiler_->mark(commands, GpuPart::Background);
        passes->particles->record(commands, scene_->descriptor(frame_index_),
                                  environment_->descriptor(), simulation_->descriptor(frame_index_),
                                  picture.view_index, picture.particle_draws, *profiler_);
        profiler_->mark(commands, GpuPart::Particles);
    }
    if (picture.ui != nullptr) {
        ui_pass_->record(commands, picture.target.extent, *picture.ui, frame_index_, *profiler_);
    }
    vk.vkCmdEndRendering(commands);
    profiler_->mark(commands, picture.ui != nullptr ? GpuPart::Interface : GpuPart::Background);
}

Status Renderer::Impl::record(const Frame& frame, std::span<const Picture> views,
                              const Picture& main, const ReadbackBuffer* readback) {
    const VolkDeviceTable& vk = device_->vk();
    const VkCommandBuffer commands = frame.commands;

    NF_RETURN_IF_ERROR(
        check(vk.vkResetCommandPool(device_->handle(), frame.pool, 0), "vkResetCommandPool"));
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    NF_RETURN_IF_ERROR(
        check(vk.vkBeginCommandBuffer(commands, &begin_info), "vkBeginCommandBuffer"));

    profiler_->begin(commands, frame_index_);
    if (const auto jobs = meshes_->jobs(); !jobs.empty()) {
        skins_->record(commands, frame_index_, jobs);
        profiler_->mark(commands, GpuPart::Objects);
    }
    if (particle_data_.points > 0) {
        simulation_->record(commands, frame_index_, scene_->descriptor(frame_index_),
                            particle_data_.emitters);
        profiler_->mark(commands, GpuPart::Particles);
    }
    for (const Picture& view : views) {
        record_picture(commands, view);
        transition(vk, commands, view.target.image, use::drawing, use::sampling);
    }
    record_picture(commands, main);

    ImageUse last = use::drawing;
    if (readback != nullptr) {
        transition(vk, commands, main.target.image, last, use::copy_source);
        readback->record_copy(commands, main.target.image);
        last = use::copy_source;
    }
    if (swapchain_) {
        // The stage is what links this layout change to the render_finished
        // semaphore that submit() signals. With STAGE_NONE presenting could start
        // too early.
        constexpr ImageUse presenting{VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                      VK_ACCESS_2_NONE};
        transition(vk, commands, main.target.image, last, presenting);
    }
    return check(vk.vkEndCommandBuffer(commands), "vkEndCommandBuffer");
}

Status Renderer::Impl::submit(const Frame& frame) {
    const VolkDeviceTable& vk = device_->vk();
    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = frame.commands;

    VkSemaphoreSubmitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = frame.image_acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSemaphoreSubmitInfo signal{};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 info{};
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &commands;
    if (swapchain_) {
        signal.semaphore = swapchain_->image(image_index_).render_finished;
        info.waitSemaphoreInfoCount = 1;
        info.pWaitSemaphoreInfos = &wait;
        info.signalSemaphoreInfoCount = 1;
        info.pSignalSemaphoreInfos = &signal;
    }
    return check(vk.vkQueueSubmit2(device_->queue(), 1, &info, frame.finished), "vkQueueSubmit2");
}

Status Renderer::Impl::present() {
    if (!swapchain_) {
        return {};
    }
    const VkSwapchainKHR swapchain = swapchain_->handle();
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &swapchain_->image(image_index_).render_finished;
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain;
    info.pImageIndices = &image_index_;
    const VkResult result = device_->vk().vkQueuePresentKHR(device_->queue(), &info);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        target_outdated_ = true;
        return {};
    }
    return check(result, "vkQueuePresentKHR");
}

Result<FrameOutcome> Renderer::Impl::render(const FrameInput& input,
                                            std::optional<Image>* capture) {
    const VolkDeviceTable& vk = device_->vk();
    const auto start = Clock::now();
    float waited = 0.0F;
    const auto add_wait = [&waited](Clock::time_point since) {
        waited += milliseconds_since(since);
    };
    Frame& frame = frames_[frame_index_];

    auto draws = resolve(input.draws);
    if (!draws) {
        return draws.error();
    }
    auto views = resolve_views(input.offscreen_views);
    if (!views) {
        return views.error();
    }

    const auto fence_wait = Clock::now();
    NF_RETURN_IF_ERROR(
        check(vk.vkWaitForFences(device_->handle(), 1, &frame.finished, VK_TRUE, no_timeout),
              "vkWaitForFences"));
    add_wait(fence_wait);
    if (frame.number > (report_ ? report_->frame : 0)) {
        report_ = {.frame = frame.number,
                   .prepare_time = frame.prepare_time,
                   .wait_time = frame.wait_time};
        profiler_->read(frame_index_, *report_);
    }
    meshes_->collect(frame.number);
    materials_->collect(frame.number);
    shaders_->collect(frame.number);
    textures_->collect(frame.number);

    Picture main;
    main.view_projection = &input.view_projection;
    main.lighting = &input.lighting;
    main.particles = input.particles;
    main.waters = input.waters;
    main.time = input.time;
    main.extent = {input.extent.width, input.extent.height};
    main.clear_colour = input.clear_colour;
    main.draws = std::move(draws).value();
    std::vector<Picture*> pictures;
    for (Picture& view : views.value()) {
        pictures.push_back(&view);
    }
    pictures.push_back(&main);
    NF_RETURN_IF_ERROR(prepare_environment(pictures));
    NF_RETURN_IF_ERROR(upload_scene(pictures));
    NF_RETURN_IF_ERROR(skins_->upload(frame_index_, meshes_->jobs()));

    // While a window is being resized the swapchain can go out of date between
    // creating it and using it. Try twice, then leave it for the next frame.
    bool ready = false;
    for (int attempt = 0; attempt < 2 && !ready; ++attempt) {
        const auto prepared = prepare_target(input.extent);
        if (!prepared) {
            return prepared.error();
        }
        if (!prepared.value()) {
            return FrameOutcome::Skipped;
        }
        main.target = current_target();
        NF_RETURN_IF_ERROR(prepare_materials(pictures));
        // What can fail because of the input comes before an image is acquired,
        // since an acquired image has to be presented.
        NF_RETURN_IF_ERROR(ui_pass_->validate(input.ui));
        NF_RETURN_IF_ERROR(ui_pass_->upload(input.ui, frame_index_));
        const auto image_wait = Clock::now();
        const auto acquired = acquire_image(frame);
        add_wait(image_wait);
        if (!acquired) {
            return acquired.error();
        }
        ready = acquired.value();
    }
    if (!ready) {
        return FrameOutcome::Skipped;
    }

    const Target target = current_target();
    main.target = target;
    main.depth = depth_->handle();
    main.depth_view = depth_->view();
    // The old contents are not needed, hence UNDEFINED. The source stages order this
    // after the previous use: for a swapchain image that is the acquire semaphore,
    // which submit() waits for at the colour output stage; for the offscreen image it
    // is the previous frame's drawing and copying.
    main.previous_use = {VK_IMAGE_LAYOUT_UNDEFINED, use::drawing.stage | use::copy_source.stage,
                         use::drawing.access};
    main.ui = &input.ui;

    std::optional<ReadbackBuffer> readback;
    Status readback_status;
    if (capture != nullptr) {
        if (swapchain_ && !swapchain_->can_capture()) {
            readback_status = make_error(ErrorCode::Unsupported,
                                         "This driver does not allow capturing window contents");
        } else if (auto created = ReadbackBuffer::create(*device_, target.extent, target.format)) {
            readback = std::move(created).value();
        } else {
            readback_status = created.error();
        }
        // Even if capturing failed, the acquired image still has to be drawn
        // and presented. The error is returned after that.
    }

    if (const Status recorded = record(frame, views.value(), main, readback ? &*readback : nullptr);
        !recorded) {
        environment_->forget(); // Nothing of what was recorded will be painted.
        return recorded.error();
    }
    // Reset only when a submit is certain to follow. Otherwise the next wait on
    // this fence would never end.
    NF_RETURN_IF_ERROR(
        check(vk.vkResetFences(device_->handle(), 1, &frame.finished), "vkResetFences"));
    NF_RETURN_IF_ERROR(submit(frame));
    frame.number = ++submitted_frames_;
    meshes_->forget_jobs();

    if (readback) {
        // Wait before anything below can return and destroy the buffer.
        NF_RETURN_IF_ERROR(
            check(vk.vkWaitForFences(device_->handle(), 1, &frame.finished, VK_TRUE, no_timeout),
                  "vkWaitForFences"));
    }
    const auto screen_wait = Clock::now(); // Some drivers wait for the screen here.
    NF_RETURN_IF_ERROR(present());
    add_wait(screen_wait);
    frame.wait_time = waited;
    frame.prepare_time = milliseconds_since(start) - waited;
    frame_index_ = (frame_index_ + 1) % frames_.size();
    ++stats_.frames_rendered;

    NF_RETURN_IF_ERROR(readback_status);
    if (readback) {
        auto image = readback->read();
        if (!image) {
            return image.error();
        }
        *capture = std::move(image).value();
    }
    return FrameOutcome::Rendered;
}

RendererStats Renderer::Impl::stats() const {
    RendererStats stats = stats_;
    stats.meshes = meshes_->size();
    stats.textures = textures_->size() - 1; // Without the white one that materials use.
    stats.materials = materials_->size();
    stats.memory_bytes = memory_in_use(*device_);
    stats.validation_active = instance_->validation_active();
    stats.validation_errors = instance_->validation_errors();
    stats.validation_warnings = instance_->validation_warnings();
    return stats;
}

Result<std::vector<GpuInfo>> list_gpus() {
    const auto instance = Instance::create({"NEXFORGE", {}, Validation::Off});
    if (!instance) {
        return instance.error();
    }
    const auto gpus = find_gpus(*instance.value(), VK_NULL_HANDLE);
    if (!gpus) {
        return gpus.error();
    }
    std::vector<GpuInfo> infos;
    for (const PhysicalGpu& gpu : gpus.value()) {
        infos.push_back(gpu.info);
    }
    return infos;
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::~Renderer() = default;

Result<std::unique_ptr<Renderer>> Renderer::create(const RendererDesc& desc) {
    auto impl = std::make_unique<Impl>();
    NF_RETURN_IF_ERROR(impl->initialise(desc));
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

Result<MeshHandle> Renderer::create_mesh(const geometry::MeshData& data) {
    return impl_->create_mesh(data);
}

Result<MeshHandle> Renderer::create_mesh(const geometry::MeshData& data,
                                         std::span<const geometry::PointWeights> weights) {
    return impl_->create_mesh(data, weights);
}

Status Renderer::set_pose(MeshHandle mesh, std::span<const Mat4> bones,
                          std::optional<std::uint32_t> shown_bone) {
    return impl_->set_pose(mesh, bones, shown_bone);
}

Status Renderer::set_weights(MeshHandle mesh, std::span<const geometry::PointWeights> weights) {
    return impl_->set_weights(mesh, weights);
}

Status Renderer::destroy_mesh(MeshHandle mesh) { return impl_->destroy_mesh(mesh); }

Result<TextureHandle> Renderer::create_texture(const Image& image, const TextureOptions& options) {
    return impl_->create_texture(image, options);
}

Result<TextureHandle> Renderer::create_render_texture(Extent extent, bool smooth_edges) {
    return impl_->create_render_texture(extent, smooth_edges);
}

Status Renderer::destroy_texture(TextureHandle texture) { return impl_->destroy_texture(texture); }

Result<MaterialHandle> Renderer::create_material(const MaterialTextures& textures) {
    return impl_->create_material(textures);
}

Result<ShaderHandle> Renderer::create_shader(std::string_view code, const ShaderOptions& options) {
    return impl_->create_shader(code, options);
}

Status Renderer::destroy_shader(ShaderHandle shader) { return impl_->destroy_shader(shader); }

Result<MaterialHandle> Renderer::create_material(const ProgrammedMaterial& material) {
    return impl_->create_material(material);
}

Status Renderer::set_values(MaterialHandle material, std::span<const Vec4> values) {
    return impl_->set_values(material, values);
}

Status Renderer::destroy_material(MaterialHandle material) {
    return impl_->destroy_material(material);
}

Result<FrameOutcome> Renderer::render(const FrameInput& input) {
    return impl_->render(input, nullptr);
}

Result<std::optional<Image>> Renderer::render_and_capture(const FrameInput& input) {
    std::optional<Image> image;
    const auto outcome = impl_->render(input, &image);
    if (!outcome) {
        return outcome.error();
    }
    return image;
}

const GpuInfo& Renderer::gpu() const { return impl_->gpu(); }
RendererStats Renderer::stats() const { return impl_->stats(); }
const std::optional<FrameReport>& Renderer::report() const { return impl_->report(); }

} // namespace nf::ray
