// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/sky.hpp"

#include "nexforge/core/assert.hpp"

#include <cmath>
#include <numbers>

namespace nf::scene {
namespace {

/// How high the sun gets above the horizon at noon.
constexpr float noon_height = radians(62.0F);

/// Sun and moon turn around this, as seen from halfway up the northern half of the Earth.
/// The sun rises at +X and is highest over +Z, so that it lights what a new camera sees.
Vec3 pole() { return {0.0F, std::cos(noon_height), -std::sin(noon_height)}; }

/// Shines from where the sun is at that hour, if the sky shows noon.
Transform light_place(float hours) {
    const Vec3 noon{0.0F, std::sin(noon_height), std::cos(noon_height)};
    const Mat4 turn = rotation(sky_rotation(hours));
    // Lights shine along -Z, so +Z points at the place in the sky.
    const Vec3 z = normalise(transform_direction(turn, noon));
    const Vec3 x = normalise(transform_direction(turn, {1.0F, 0.0F, 0.0F}));
    const Vec3 y = cross(z, x);
    // A little away from the middle, so that one sees where they are.
    return {z * 1.2F, quat_from_axes(x, y, z), {1.0F, 1.0F, 1.0F}};
}

} // namespace

Quat sky_rotation(float hours) {
    // Eastwards is +X, where the sun comes from.
    const float turn = std::remainder(hours - 12.0F, 24.0F) / 24.0F;
    return normalise(axis_angle(pole(), -turn * 2.0F * std::numbers::pi_v<float>));
}

float time_of_day(Quat q) {
    const Vec3 axis = pole();
    const float along = q.x * axis.x + q.y * axis.y + q.z * axis.z;
    const float angle = 2.0F * std::atan2(along, q.w);
    const float hours = 12.0F - angle * 12.0F / std::numbers::pi_v<float>;
    const float wrapped = hours - 24.0F * std::floor(hours / 24.0F);
    return wrapped < 24.0F ? wrapped : 0.0F; // Rounding can reach the 24.
}

Entity add_sky(Scene& scene) {
    const Entity sky = scene.create("Sky");
    Components air;
    air.sky = SkyComponent{};
    Components sun;
    sun.light = LightComponent{LightComponent::Type::Directional, {1.0F, 0.96F, 0.90F}, 2.2F};
    Components moon;
    moon.light = LightComponent{LightComponent::Type::Moon, {0.62F, 0.76F, 1.0F}, 0.4F};
    Components clouds;
    clouds.clouds = CloudsComponent{};
    Components fog;
    fog.fog = FogComponent{};
    const Entity sun_entity = scene.create("Sun", sky);
    const Entity moon_entity = scene.create("Moon", sky);
    const Entity clouds_entity = scene.create("Clouds", sky);
    const Entity fog_entity = scene.create("Fog", sky);
    const Status results[] = {
        scene.set_components(sky, air),
        scene.set_local(sky, {{0.0F, 4.0F, 0.0F}, sky_rotation(15.5F), {1.0F, 1.0F, 1.0F}}),
        scene.set_components(sun_entity, sun),
        scene.set_local(sun_entity, light_place(12.0F)),
        scene.set_components(moon_entity, moon),
        // Rises before the sun sets, so that for a while there are both.
        scene.set_local(moon_entity, light_place(2.0F)),
        scene.set_components(clouds_entity, clouds),
        scene.set_components(fog_entity, fog),
    };
    for (const Status& result : results) {
        NF_VERIFY(result.ok(), "the parts of a new sky are valid");
    }
    return sky;
}

} // namespace nf::scene
