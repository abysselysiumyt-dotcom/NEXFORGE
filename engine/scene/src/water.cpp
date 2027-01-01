// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/water.hpp"

#include "nexforge/core/assert.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace nf::scene {
namespace {

using W = WaterComponent;
constexpr std::array numbers{
    WaterNumber{"wave_height", &W::wave_height, 0.0F, 30.0F},
    WaterNumber{"wave_length", &W::wave_length, 0.1F, 1000.0F},
    WaterNumber{"wave_direction", &W::wave_direction, -360.0F, 360.0F},
    WaterNumber{"wave_speed", &W::wave_speed, 0.0F, 10.0F},
    WaterNumber{"clarity", &W::clarity, 0.01F, 1000.0F},
    WaterNumber{"foam", &W::foam, 0.0F, 1.0F},
    WaterNumber{"density", &W::density, 1.0F, 20000.0F},
};

constexpr float pi = std::numbers::pi_v<float>;
constexpr float gravity = 9.81F;

/// Evenly spread from 0 to 1, without a pattern that one could see. The golden ratio.
float spread(std::size_t i, float start) {
    const float value = start + static_cast<float>(i) * 0.618034F;
    return value - std::floor(value);
}

} // namespace

std::span<const WaterNumber> water_numbers() { return numbers; }

Vec2 WaterArea::local(Vec3 world) const {
    const float x = world.x - centre.x;
    const float z = world.z - centre.z;
    return {x * axis.x + z * axis.y, z * axis.x - x * axis.y};
}

bool WaterArea::covers(Vec3 world) const {
    const Vec2 place = local(world);
    return endless || (std::abs(place.x) <= half_size.x && std::abs(place.y) <= half_size.y);
}

WaterArea water_area(const WaterComponent& water, const Mat4& world) {
    const auto column = [&](std::size_t i) {
        return Vec3{world.at(0, i), world.at(1, i), world.at(2, i)};
    };
    WaterArea area;
    area.centre = column(3);
    area.half_size = {length(column(0)) * 0.5F, length(column(2)) * 0.5F};
    area.depth = length(column(1));
    area.endless = water.endless;
    const float flat = std::hypot(world.at(0, 0), world.at(2, 0));
    if (flat > 1e-6F) { // Otherwise it stands on its side, and has no direction.
        area.axis = {world.at(0, 0) / flat, world.at(2, 0) / flat};
    }
    return area;
}

Waves waves_of(const WaterComponent& water, float depth, double seconds) {
    Waves result;
    // Like the wind of clouds: 0 goes to -Z, and 90 to +X.
    const float main = radians(water.wave_direction);
    float squares = 0.0F;
    float length = water.wave_length * 1.25F;
    for (std::size_t i = 0; i < wave_count; ++i) {
        Wave& wave = result.waves.at(i);
        // Long waves follow the wind. Small ones go everywhere, or else one would see stripes.
        const float wide = radians(40.0F + 90.0F * static_cast<float>(i) / float{wave_count});
        const float angle = main + wide * (2.0F * spread(i, 0.5F) - 1.0F);
        const float k = 2.0F * pi / length;
        wave.turn = {std::sin(angle) * k, -std::cos(angle) * k};
        wave.height = std::pow(length, 1.15F);
        squares += wave.height * wave.height;
        // Long waves are faster, except in shallow water.
        const float deep = water.endless ? 1.0F : std::tanh(k * depth);
        wave.speed = std::sqrt(gravity * k * deep) * water.wave_speed;
        // Worked out with enough digits for hours.
        const double turns = double{wave.speed} * seconds / (2.0 * std::numbers::pi);
        wave.phase =
            2.0F * pi * (spread(i * 7, 0.13F) - static_cast<float>(turns - std::floor(turns)));
        length *= 0.79F;
    }
    // The usual measure: the height from trough to crest of the larger waves is four times the
    // standard deviation.
    const float factor = water.wave_height * 0.25F / std::sqrt(0.5F * squares);
    float steepness = 0.0F;
    for (std::size_t i = 0; i < wave_count; ++i) {
        Wave& wave = result.waves.at(i);
        wave.height *= factor;
        if (i < tall_wave_count) {
            steepness += wave.height * std::hypot(wave.turn.x, wave.turn.y);
        }
    }
    // Steeper than this, the surface would fold over itself.
    result.pinch = std::min(1.0F, 0.9F / std::max(steepness, 1e-6F));
    return result;
}

WaterPoint water_at(const Waves& waves, Vec2 place) {
    // Water at a place comes from beside it. Looks for where from, in a few steps.
    Vec2 from = place;
    WaterPoint point;
    constexpr int steps = 5;
    for (int step = 0; step < steps; ++step) {
        Vec2 moved;
        Vec3 along{1.0F, 0.0F, 0.0F}; // How the surface changes along X and along Z.
        Vec3 across{0.0F, 0.0F, 1.0F};
        point = {};
        for (std::size_t i = 0; i < tall_wave_count; ++i) {
            const Wave& wave = waves.waves.at(i);
            const float k = std::hypot(wave.turn.x, wave.turn.y);
            const float angle = wave.turn.x * from.x + wave.turn.y * from.y + wave.phase;
            const float up = wave.height * std::cos(angle);
            const float side = wave.height * std::sin(angle);
            const Vec2 to{wave.turn.x / k, wave.turn.y / k};
            const float pinch = waves.pinch;
            moved.x -= pinch * to.x * side;
            moved.y -= pinch * to.y * side;
            point.height += up;
            along = along + Vec3{-pinch * to.x * wave.turn.x * up, -wave.turn.x * side,
                                 -pinch * to.y * wave.turn.x * up};
            across = across + Vec3{-pinch * to.x * wave.turn.y * up, -wave.turn.y * side,
                                   -pinch * to.y * wave.turn.y * up};
            point.velocity =
                point.velocity + Vec3{pinch * to.x * up * wave.speed, side * wave.speed,
                                      pinch * to.y * up * wave.speed};
        }
        point.normal = normalise(cross(across, along));
        from = {place.x - moved.x, place.y - moved.y};
    }
    return point;
}

const char* name_of(WaterKind kind) {
    static constexpr std::array names{"Pool", "Lake", "Sea"};
    static_assert(names.size() == all_water_kinds.size());
    return names.at(static_cast<std::size_t>(kind));
}

Entity add_water(Scene& scene, WaterKind kind, Vec3 place) {
    Components components;
    WaterComponent& water = components.water.emplace();
    Status status;
    const auto set = [&](Entity entity, const Transform& where, const Components& what) {
        for (const Status& result :
             {scene.set_local(entity, where), scene.set_components(entity, what)}) {
            status = status ? result : status;
        }
    };
    Entity added;
    switch (kind) {
    case WaterKind::Pool: {
        added = scene.create(name_of(kind));
        set(added, {place, {}, {1.0F, 1.0F, 1.0F}}, {});
        water.wave_height = 0.03F;
        water.wave_length = 1.5F;
        water.colour = {0.02F, 0.22F, 0.26F};
        water.clarity = 4.0F;
        water.foam = 0.15F;
        constexpr float width = 8.0F;
        constexpr float long_side = 5.0F;
        constexpr float wall = 0.3F;
        constexpr float height = 1.1F;
        set(scene.create("Water", added),
            {{0.0F, height - 0.15F, 0.0F}, {}, {width, height - 0.25F, long_side}}, components);
        Components tiles;
        tiles.shape = ShapeComponent{Shape::Cube, {0.55F, 0.68F, 0.72F}};
        tiles.shape->roughness = 0.35F;
        tiles.body.emplace();
        Components rim = tiles;
        rim.shape->colour = {0.70F, 0.68F, 0.64F};
        rim.shape->roughness = 0.7F;
        set(scene.create("Floor", added),
            {{0.0F, 0.05F, 0.0F}, {}, {width + wall, 0.1F, long_side + wall}}, tiles);
        for (const float side : {-1.0F, 1.0F}) {
            set(scene.create("Wall", added),
                {{side * (width + wall) * 0.5F, height * 0.5F, 0.0F},
                 {},
                 {wall, height, long_side + 2.0F * wall}},
                rim);
            set(scene.create("Wall", added),
                {{0.0F, height * 0.5F, side * (long_side + wall) * 0.5F},
                 {},
                 {width, height, wall}},
                rim);
        }
        break;
    }
    case WaterKind::Lake:
        added = scene.create(name_of(kind));
        water.wave_height = 0.12F;
        water.wave_length = 4.0F;
        water.colour = {0.02F, 0.11F, 0.10F};
        water.clarity = 2.5F;
        set(added, {place, {}, {60.0F, 4.0F, 60.0F}}, components);
        break;
    case WaterKind::Sea:
        added = scene.create(name_of(kind));
        water.endless = true;
        water.wave_height = 0.6F;
        water.wave_length = 14.0F;
        set(added, {place, {}, {100.0F, 20.0F, 100.0F}}, components);
        break;
    }
    NF_VERIFY(status.ok(), "ready-made water is valid");
    return added;
}

} // namespace nf::scene
