// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/allocator.hpp"

#include "nexforge/ray/renderer.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace nf::ray::vulkan {

// What the mesh shaders read. Must match shaders/scene.glsl.

struct ViewData {
    Mat4 clip_from_world;
    std::array<Vec4, 3> rays;
    Vec4 eye;
    Vec4 sky;
    Vec4 ground;
    std::array<std::uint32_t, 4> lights{};
    Vec4 background;
    Vec4 sun_direction;
    Vec4 sun_light;
    Vec4 moon_direction;
    Vec4 moon_light;
    Vec4 sun_colour;
    Vec4 moon_colour;
    Vec4 clouds;
    Vec4 cloud_picture;
    Vec4 fog;
    Vec4 fog_colour;
    std::array<Mat4, 4> shadow_from_world;
    Vec4 shadow_texels;
    Vec4 behind;

    friend bool operator==(const ViewData&, const ViewData&) = default;
};
static_assert(sizeof(ViewData) == 640);

struct ObjectData {
    Mat4 world_from_object;
    std::array<Vec4, 3> normal_columns;
    Vec4 colour;
    Vec4 emission;
    Vec4 surface;
};
static_assert(sizeof(ObjectData) == 160);

/// Must match shaders/particle.glsl.
struct EmitterData {
    Mat4 world;
    std::array<std::uint32_t, 4> program{};
    Vec4 clock;
    std::array<std::uint32_t, 4> sizes{};
    std::array<std::uint32_t, 4> places{};
    std::array<std::uint32_t, 4> source{};
    Vec4 inherit;
    Vec4 sprite;
    std::array<std::uint32_t, 4> look{};
    Vec4 trail;
};
static_assert(sizeof(EmitterData) == 208);

/// Must match shaders/water.glsl.
struct WaterData {
    Vec4 centre;
    Vec4 area;
    Vec4 colour;
    Vec4 look;
    Vec4 grid;
    Vec2 ripple_size;
    std::uint32_t ripple_first = 0;
    std::uint32_t mirror_steps = 0;
    std::array<std::uint32_t, 4> counts{};
    std::array<Vec4, Water::wave_count> waves;
};
static_assert(sizeof(WaterData) == 496);

struct LightData {
    Vec4 position;
    Vec4 strength;
};
static_assert(sizeof(LightData) == 32);

/// Where a camera is, given only its matrix. w is 1, or 0 for a parallel projection. In that
/// case the result is the direction to the viewer.
[[nodiscard]] Vec4 eye_from(const Mat4& clip_from_world);

/// Hands all views, objects and lights of a frame to the shaders. `numbers` says for each
/// instance that is drawn which object it is, and `values` are the numbers of materials.
class SceneBuffers {
  public:
    [[nodiscard]] static Result<std::unique_ptr<SceneBuffers>> create(const Device& device);

    SceneBuffers(const SceneBuffers&) = delete;
    SceneBuffers& operator=(const SceneBuffers&) = delete;
    /// The GPU must be idle.
    ~SceneBuffers();

    /// `frame` must have finished its previous use.
    [[nodiscard]] Status upload(std::size_t frame, std::span<const ViewData> views,
                                std::span<const ObjectData> objects,
                                std::span<const LightData> lights,
                                std::span<const std::uint32_t> numbers,
                                std::span<const EmitterData> emitters, std::span<const Vec4> values,
                                std::span<const WaterData> waters, std::span<const Vec4> ripples,
                                std::span<const Vec4> particle_data);

    [[nodiscard]] VkDescriptorSet descriptor(std::size_t frame) const {
        return frames_[frame].descriptor;
    }
    [[nodiscard]] VkDescriptorSetLayout descriptor_layout() const { return layout_; }

  private:
    struct PerFrame {
        std::array<std::optional<Buffer>, 9> buffers;
        VkDescriptorSet descriptor = VK_NULL_HANDLE;
    };

    explicit SceneBuffers(const Device& device) : device_(device) {}
    [[nodiscard]] Status write(PerFrame& frame, std::uint32_t binding, const void* data,
                               VkDeviceSize size);

    const Device& device_;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    std::array<PerFrame, frames_in_flight> frames_;
};

} // namespace nf::ray::vulkan
