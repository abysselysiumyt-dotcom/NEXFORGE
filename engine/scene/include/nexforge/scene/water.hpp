// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <array>
#include <span>
#include <vector>

namespace nf::scene {

/// A number of a WaterComponent, with its name in scene files and its limits.
struct WaterNumber {
    const char* name;
    float WaterComponent::*value;
    float low;
    float high;
};
[[nodiscard]] std::span<const WaterNumber> water_numbers();

/// Where the water of an entity is. Water is always level, so only turning around the Y axis
/// counts, and the scale is its size in metres.
struct WaterArea {
    Vec3 centre;           ///< Of the surface, without waves.
    Vec2 axis{1.0F, 0.0F}; ///< Where its own X axis points to, along X and Z. Length 1.
    Vec2 half_size;        ///< Along its own X and Z axes.
    float depth = 0.0F;
    bool endless = false; ///< Everywhere, and without a bottom.

    /// Along its own axes, from the centre.
    [[nodiscard]] Vec2 local(Vec3 world) const;
    /// Whether a place is above, in or below the water, whatever its height.
    [[nodiscard]] bool covers(Vec3 world) const;
};
[[nodiscard]] WaterArea water_area(const WaterComponent& water, const Mat4& world);

/// One of the waves that together make the surface.
struct Wave {
    Vec2 turn;           ///< Radians per metre along X and Z. Points to where it goes.
    float height = 0.0F; ///< Above the middle, in metres.
    float phase = 0.0F;  ///< At the origin, in radians. Changes with time.
    float speed = 0.0F;  ///< How fast the phase changes, in radians per second.
};
/// The longest come first.
inline constexpr std::size_t wave_count = 24;
/// Only so many of them move the surface. The others are so small that they just change how it
/// reflects light.
inline constexpr std::size_t tall_wave_count = 12;

struct Waves {
    std::array<Wave, wave_count> waves;
    /// How far water moves to the side, compared with its way up. Makes crests sharp.
    float pinch = 1.0F;
};
/// They depend only on the settings, the depth and the time, so they are the same everywhere.
[[nodiscard]] Waves waves_of(const WaterComponent& water, float depth, double seconds);

struct WaterPoint {
    float height = 0.0F; ///< Above the surface without waves.
    Vec3 normal{0.0F, 1.0F, 0.0F};
    Vec3 velocity; ///< Of the water there.
};
/// The surface above or below a place in the world.
[[nodiscard]] WaterPoint water_at(const Waves& waves, Vec2 place);

/// Ripples on the water of an entity, in rows along its own X axis.
struct Ripples {
    EntityId water;
    Vec2 half_size; ///< The part of the water that has them, around its middle.
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    /// Height in metres, the slopes along X and Z, and foam from 0 to 1.
    std::span<const Vec4> points;
};

/// Ready-made water.
enum class WaterKind {
    Pool, ///< With walls and a floor.
    Lake,
    Sea,
};
inline constexpr std::array all_water_kinds{WaterKind::Pool, WaterKind::Lake, WaterKind::Sea};
[[nodiscard]] const char* name_of(WaterKind kind);
/// Adds one at the top level.
Entity add_water(Scene& scene, WaterKind kind, Vec3 place);

} // namespace nf::scene
