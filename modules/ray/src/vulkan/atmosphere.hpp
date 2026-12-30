// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

#include <array>
#include <cstdint>
#include <optional>

// The parts of sky and shadows that the CPU works out. Nothing here needs a GPU.
namespace nf::ray::vulkan {

/// How much of the red, green and blue light from this direction reaches the ground.
/// `height` is the Y of the direction, whose length is 1. The rest gets lost in the air.
[[nodiscard]] Vec3 light_through_air(float height);

/// How dark the sky is with the sun at this height: 0 by day, 1 at night.
[[nodiscard]] float night(float sun_height);

/// A camera, taken apart. A perspective one sees x and y, both from -1 to 1, in the
/// direction right * x + down * y + forward.
struct CameraRays {
    Vec3 eye;
    Vec3 right;
    Vec3 down;
    Vec3 forward;
};
/// Nothing for a parallel projection and for matrices that are no camera.
[[nodiscard]] std::optional<CameraRays> camera_rays(const Mat4& clip_from_world);

inline constexpr std::size_t cascade_count = 4;

/// One of the pictures that the sun takes of the scene, to see what is in its shadow.
struct Cascade {
    Mat4 shadow_from_world;
    Vec3 centre; ///< Of what it covers.
    float radius = 0.0F;
    float texel = 0.0F; ///< Its size in the world.
};
/// Splits what the camera sees into parts that get larger with distance. They move in whole
/// pixels, so that shadows do not shimmer when the camera moves. `resolution` is the width
/// of one picture.
[[nodiscard]] std::array<Cascade, cascade_count>
make_cascades(const CameraRays& camera, Vec3 to_light, std::uint32_t resolution);
/// Whether an object can throw a shadow into this part. Give a ball around it, before `world`
/// is applied.
[[nodiscard]] bool in_reach(const Cascade& cascade, const Mat4& world, Vec3 centre, float radius);

} // namespace nf::ray::vulkan
