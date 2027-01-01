// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/water.hpp"
#include "nexforge/scene_physics/scene_player.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace nf;
using namespace nf::scene;
using doctest::Approx;

namespace {

Entity add_block(Scene& scene, float mass, Vec3 place, Shape shape = Shape::Cube) {
    Components components;
    components.shape = ShapeComponent{shape};
    components.body = BodyComponent{BodyComponent::Type::Moving, mass};
    const Entity entity = scene.create("Block");
    REQUIRE(scene.set_components(entity, components).ok());
    REQUIRE(scene.set_local(entity, {place, {}, {1, 1, 1}}).ok());
    return entity;
}

Entity add_still_water(Scene& scene, Vec3 size) {
    Components components;
    components.water.emplace().wave_height = 0.0F;
    const Entity entity = scene.create("Water");
    REQUIRE(scene.set_components(entity, components).ok());
    REQUIRE(scene.set_local(entity, {{}, {}, size}).ok());
    return entity;
}

std::unique_ptr<ScenePlayer> play(const Scene& scene, int steps) {
    auto player = ScenePlayer::create(scene, {});
    REQUIRE(player.ok());
    for (int i = 0; i < steps; ++i) {
        player.value()->step();
    }
    return std::move(player).value();
}

} // namespace

TEST_CASE("Waves are as high and as fast as their settings say") {
    WaterComponent water;
    water.endless = true;
    water.wave_height = 2.0F;
    water.wave_length = 20.0F;
    const Waves waves = waves_of(water, 1.0F, 0.0);
    double sum = 0.0;
    double squares = 0.0;
    int count = 0;
    for (float x = -300.0F; x < 300.0F; x += 3.1F) {
        for (float z = -300.0F; z < 300.0F; z += 3.7F) {
            const float height = water_at(waves, {x, z}).height;
            sum += height;
            squares += double{height} * height;
            ++count;
        }
    }
    CHECK(std::abs(sum / count) < 0.1);
    CHECK(4.0 * std::sqrt(squares / count) == Approx(2.0).epsilon(0.12));

    // In deep water, a wave of 25 m goes at 6.25 m/s. This is the textbook formula.
    const Wave& first = waves.waves[0];
    CHECK(first.speed / std::hypot(first.turn.x, first.turn.y) ==
          Approx(std::sqrt(9.81 * 25.0 / 6.283185)).epsilon(0.001));
    // In shallow water it is slower.
    water.endless = false;
    const Wave shallow = waves_of(water, 0.5F, 0.0).waves[0];
    CHECK(shallow.speed / std::hypot(shallow.turn.x, shallow.turn.y) ==
          Approx(std::sqrt(9.81 * 0.5)).epsilon(0.01));
    // A flat surface stays flat.
    water.wave_height = 0.0F;
    CHECK(water_at(waves_of(water, 1.0F, 5.0), {3, 4}).height == 0.0F);
    CHECK(water_at(waves_of(water, 1.0F, 5.0), {3, 4}).normal.y == Approx(1.0F));
}

TEST_CASE("The slope and the speed of waves fit to how they move") {
    WaterComponent water;
    water.endless = true;
    water.wave_height = 1.0F;
    water.wave_length = 15.0F;
    for (const double time : {0.0, 3.0, 7200.0}) {
        const Waves waves = waves_of(water, 5.0F, time);
        for (const Vec2 place : {Vec2{0, 0}, Vec2{12.5F, -3}, Vec2{-40, 77}}) {
            constexpr float d = 0.02F;
            const WaterPoint point = water_at(waves, place);
            const float east = water_at(waves, {place.x + d, place.y}).height;
            const float west = water_at(waves, {place.x - d, place.y}).height;
            const float north = water_at(waves, {place.x, place.y + d}).height;
            const float south = water_at(waves, {place.x, place.y - d}).height;
            CHECK(-point.normal.x / point.normal.y ==
                  Approx((east - west) / (2 * d)).epsilon(0.02).scale(1));
            CHECK(-point.normal.z / point.normal.y ==
                  Approx((north - south) / (2 * d)).epsilon(0.02).scale(1));
            // At a fixed place, the surface rises with the water, and as slopes pass by.
            constexpr double moment = 0.005;
            const float later = water_at(waves_of(water, 5.0F, time + moment), place).height;
            const float sooner = water_at(waves_of(water, 5.0F, time - moment), place).height;
            const float rising = point.velocity.y + (point.velocity.x * point.normal.x +
                                                     point.velocity.z * point.normal.z) /
                                                        point.normal.y;
            CHECK(rising == Approx((later - sooner) / (2 * moment)).epsilon(0.05).scale(1));
        }
    }
}

TEST_CASE("Water lies level where its entity is, in its size") {
    Scene scene;
    const Entity entity = scene.create("Water");
    Components components;
    components.water.emplace();
    REQUIRE(scene.set_components(entity, components).ok());
    const Quat turned = quat_from_euler({0, radians(90.0F), 0});
    REQUIRE(scene.set_local(entity, {{1, 2, 3}, turned, {20, 4, 6}}).ok());
    const WaterArea area = water_area(*components.water, scene.world_matrix(entity));
    CHECK(area.half_size.x == Approx(10.0F));
    CHECK(area.half_size.y == Approx(3.0F));
    CHECK(area.depth == Approx(4.0F));
    CHECK(area.covers({1, 50, 12})); // Its long side goes along Z now.
    CHECK_FALSE(area.covers({10, 2, 3}));
    const Vec2 local = area.local({1, 0, 8});
    CHECK(std::abs(local.x) == Approx(5.0F));
    CHECK(std::abs(local.y) < 1e-4F);
}

TEST_CASE("Light things float as deep as their weight says, and heavy ones sink") {
    Scene scene;
    add_still_water(scene, {20, 5, 20});
    const Entity half = add_block(scene, 500.0F, {-4, 1, 0});
    const Entity most = add_block(scene, 900.0F, {0, 1, 0});
    const Entity feather = add_block(scene, 1.0F, {4, 1, 0});
    const Entity heavy = add_block(scene, 2000.0F, {0, 1, 5});
    const Entity outside = add_block(scene, 500.0F, {30, 1, 0});
    const Entity ball = add_block(scene, 523.6F / 2.0F, {-4, 1, 5}, Shape::Sphere);
    const auto player = play(scene, 60 * 25);
    const auto height = [&](Entity entity) { return player->scene().local(entity).position.y; };
    // A cube that weighs half as much as water is half below the surface.
    CHECK(height(half) == Approx(0.0F).epsilon(0.03).scale(1));
    CHECK(height(most) == Approx(-0.4F).epsilon(0.03).scale(1));
    CHECK(height(ball) == Approx(0.0F).epsilon(0.03).scale(1));
    CHECK(height(feather) > 0.3F);
    CHECK(height(feather) < 0.55F);
    CHECK(height(heavy) < -4.0F);
    CHECK(height(outside) < -100.0F);
}

TEST_CASE("Things in waves move up and down with them") {
    Scene scene;
    Components components;
    WaterComponent& water = components.water.emplace();
    water.endless = true;
    water.wave_height = 1.5F;
    water.wave_length = 25.0F;
    REQUIRE(scene.set_components(scene.create("Sea"), components).ok());
    const Entity block = add_block(scene, 400.0F, {0, 0.5F, 0});
    auto player = ScenePlayer::create(scene, {});
    REQUIRE(player.ok());
    float low = 100.0F;
    float high = -100.0F;
    float farthest = 0.0F;
    for (int i = 0; i < 60 * 30; ++i) {
        player.value()->step();
        const Vec3 place = player.value()->scene().local(block).position;
        const Waves waves = waves_of(water, 1.0F, player.value()->time());
        const float surface = water_at(waves, {place.x, place.z}).height;
        if (i > 300) {
            low = std::min(low, place.y);
            high = std::max(high, place.y);
            farthest = std::max(farthest, std::abs(place.y - surface));
        }
    }
    CHECK(high - low > 0.8F);
    CHECK(farthest < 0.6F);
}

TEST_CASE("What falls into water makes ripples, which run to the sides and calm down") {
    Scene scene;
    const Entity pond = add_still_water(scene, {8, 2, 6});
    add_block(scene, 300.0F, {0, 3, 0}, Shape::Sphere);
    auto player = play(scene, 30);
    CHECK(player->ripples().empty()); // Still in the air.
    for (int i = 0; i < 60; ++i) {
        player->step();
    }
    auto ripples = player->ripples();
    REQUIRE(ripples.size() == 1);
    CHECK(ripples[0].water == scene.id(pond));
    CHECK(ripples[0].half_size.x == 4.0F);
    REQUIRE(ripples[0].points.size() == std::size_t{ripples[0].columns} * ripples[0].rows);
    const auto highest = [&] {
        float most = 0.0F;
        const auto now = player->ripples();
        for (const Vec4& point : now.at(0).points) {
            REQUIRE(std::isfinite(point.x));
            most = std::max(most, std::abs(point.x));
        }
        return most;
    };
    const float first = highest();
    CHECK(first > 0.02F);
    CHECK(first <= 0.5F);
    for (int i = 0; i < 60 * 20; ++i) {
        player->step();
    }
    CHECK(highest() < first * 0.35F);

    // The same again gives exactly the same.
    const auto again = play(scene, 90);
    const auto other = play(scene, 90);
    const auto first_points = again->ripples();
    const auto other_points = other->ripples();
    CHECK(std::ranges::equal(first_points.at(0).points, other_points.at(0).points));
}

TEST_CASE("Ripples of wide water stay finite and leave at the edge") {
    RippleField field({1000, 1000}, true, 50.0F);
    CHECK(field.half_size().x < 30.0F);
    CHECK(field.still());
    const RippleField::Body body{{0, 0}, 1.0F, 2.0F};
    for (int i = 0; i < 60; ++i) {
        field.step({&body, i % 20 < 10 ? 1U : 0U}, 1.0F / 60.0F);
    }
    CHECK_FALSE(field.still());
    for (int i = 0; i < 60 * 60; ++i) {
        field.step({}, 1.0F / 60.0F);
    }
    CHECK(field.still());
}

TEST_CASE("Ready-made water is valid, and a scene file keeps it") {
    Scene scene;
    for (const WaterKind kind : all_water_kinds) {
        const Entity added = add_water(scene, kind, {0, 1, 0});
        CHECK(scene.name(added) == name_of(kind));
    }
    const auto again = scene_from_text(scene_to_text(scene).value());
    REQUIRE(again.ok());
    CHECK(scene_to_text(again.value()).value() == scene_to_text(scene).value());
}

TEST_CASE("The volume of shapes is right, also when they are turned or modeled") {
    const Mat4 world = Transform{{3, 4, 5}, quat_from_euler({1, 2, 3}), {2, 1, 0.5F}}.matrix();
    CHECK(volume_of({Shape::Cube}, world) == Approx(1.0F));
    CHECK(volume_of({Shape::Sphere}, world) == Approx(0.5236F).epsilon(0.001));
    CHECK(volume_of({Shape::Plane}, world) == 0.0F);
    ShapeComponent cylinder{Shape::Custom};
    cylinder.mesh = MeshRef(geometry::poly_cylinder());
    CHECK(volume_of(cylinder, world) == Approx(0.7854F).epsilon(0.02));
}

TEST_CASE("Format version 12 stays readable") {
    const auto loaded =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_12.nfscene");
    REQUIRE(loaded.ok());
    const Scene& scene = loaded.value();
    const auto& pond = scene.components(scene.children({})[0]).water;
    REQUIRE(pond.has_value());
    CHECK_FALSE(pond->endless);
    CHECK_FALSE(pond->ripples);
    CHECK(pond->colour == Vec3{0.25F, 0.5F, 1.0F});
    CHECK(pond->wave_height == 0.5F);
    CHECK(pond->wave_length == 6.0F);
    CHECK(pond->clarity == 2.0F);
    CHECK(pond->density == 1025.0F);
    CHECK(pond->foam == WaterComponent{}.foam); // Left out.
    CHECK(scene.components(scene.children({})[1]).water->endless);
}
