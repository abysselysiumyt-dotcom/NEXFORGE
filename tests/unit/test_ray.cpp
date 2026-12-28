// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"

#include <doctest/doctest.h>

#include <cmath>

using namespace nf;
using namespace nf::geometry;

namespace {

constexpr Vec3 forward{0.0F, 0.0F, -1.0F};

scene::Entity add(scene::Scene& scene, const char* name, scene::Shape shape,
                  const scene::Transform& local, scene::Entity parent = {}) {
    const auto entity = scene.create(name, parent);
    REQUIRE(scene.set_local(entity, local).ok());
    REQUIRE(scene.set_shape(entity, scene::ShapeComponent{shape, {1, 1, 1}}).ok());
    return entity;
}

} // namespace

TEST_CASE("Rays hit a cube at the right distance, and miss beside it") {
    const MeshData cube = make_cube(2.0F);
    CHECK(*intersect({{0, 0, 5}, forward}, cube, {}) == doctest::Approx(4.0));
    CHECK(*intersect({{0.99F, 0.99F, 5}, forward}, cube, {}) == doctest::Approx(4.0));
    CHECK_FALSE(intersect({{1.01F, 0, 5}, forward}, cube, {}).has_value());
    CHECK_FALSE(intersect({{0, 0, -5}, forward}, cube, {}).has_value()); // Behind.
    // From inside, only backs are in the way, and those are not drawn either.
    CHECK_FALSE(intersect({{0, 0, 0}, forward}, cube, {}).has_value());
}

TEST_CASE("Rays work with every kind of transform") {
    const MeshData cube = make_cube(1.0F);
    const Mat4 mirrored = translation({0, 0, -10}) * scaling({-2.0F, 3.0F, 4.0F});
    CHECK(*intersect({{0.9F, 1.4F, 0}, forward}, cube, mirrored) == doctest::Approx(8.0));
    const Mat4 flat = translation({0, 0, -10}) * scaling({2.0F, 2.0F, 0.0F});
    CHECK(*intersect({{0.5F, 0.5F, 0}, forward}, cube, flat) == doctest::Approx(10.0));
    const Mat4 nothing = scaling({0.0F, 0.0F, 0.0F});
    CHECK_FALSE(intersect({{0, 0, 5}, forward}, cube, nothing).has_value());
}

TEST_CASE("A plane is hit from above only, also when mirrored") {
    const MeshData plane = make_plane(2.0F, 2.0F);
    const Vec3 down{0, -1, 0};
    for (const Mat4& m : {Mat4{}, scaling({-1.0F, 1.0F, 1.0F})}) {
        CHECK(intersect({{0.5F, 3, 0.2F}, down}, plane, m).has_value());
        CHECK_FALSE(intersect({{0.5F, -3, 0.2F}, -down}, plane, m).has_value());
    }
}

TEST_CASE("The nearest entity is picked, through the hierarchy") {
    scene::Scene scene;
    const auto group = scene.create("group");
    REQUIRE(scene.set_local(group, {{0, 0, -4}, {}, {1, 1, 1}}).ok());
    const auto near_cube = add(scene, "near", scene::Shape::Cube, {}, group);
    const auto far_sphere =
        add(scene, "far", scene::Shape::Sphere, {{0.6F, 0, -9}, {}, {3.0F, 3.0F, 3.0F}});
    const ScenePicker picker;
    CHECK(picker.pick(scene, {{0, 0, 0}, forward})->entity == near_cube);
    CHECK(picker.pick(scene, {{0, 0, 0}, forward})->distance == doctest::Approx(3.5));
    CHECK(picker.pick(scene, {{0.8F, 0, 0}, forward})->entity == far_sphere);
    CHECK_FALSE(picker.pick(scene, {{5, 0, 0}, forward}).has_value());
}

TEST_CASE("The ray under a pixel goes to the point that is drawn there") {
    scene::OrbitCamera camera({1, 2, 3}, 7.0F, 0.8F, 0.5F);
    camera.pan(0.2F, -0.3F);
    const float aspect = 1.7F;
    for (const Vec3 point : {Vec3{1, 2, 3}, Vec3{0, 1, 2}, Vec3{3, 2.5F, 4}}) {
        const Vec3 clip = transform_point(camera.view_projection(aspect), point);
        const Vec3 direction = camera.ray_direction(clip.x, clip.y, aspect);
        CHECK(length(direction) == doctest::Approx(1.0));
        CHECK(length(cross(point - camera.position(), direction)) < 1e-3F);
    }
}

TEST_CASE("Closest points and plane hits") {
    const Ray ray{{0, 5, 3}, {0, -1, 0}};
    CHECK(*closest_on_line(ray, {0, 0, 0}, {0, 0, 1}) == doctest::Approx(3.0));
    CHECK_FALSE(closest_on_line(ray, {1, 0, 0}, {0, 1, 0}).has_value());
    CHECK(*intersect_plane(ray, {9, 1, 9}, {0, 1, 0}) == doctest::Approx(4.0));
    CHECK_FALSE(intersect_plane(ray, {0, 9, 0}, {0, 1, 0}).has_value());
    CHECK_FALSE(intersect_plane(ray, {0, 0, 0}, {1, 0, 0}).has_value());
}

TEST_CASE("Outlines") {
    // Straight ahead, only the front face of a cube is seen: four edges, each of
    // length 1. The diagonals inside the faces must not appear.
    const SilhouetteFinder cube(make_cube(1.0F));
    const auto front = cube.find({}, {0, 0, 10});
    CHECK(front.size() == 4);
    for (const auto& [a, b] : front) {
        CHECK(length(a - b) == doctest::Approx(1.0));
    }
    // From a corner, the outline is a hexagon. The same for a mirrored cube.
    CHECK(cube.find({}, {5, 5, 5}).size() == 6);
    CHECK(cube.find(scaling({-1, 1, 1}), {5, 5, 5}).size() == 6);
    // The rim of an open mesh always belongs to the outline.
    CHECK(SilhouetteFinder(make_plane()).find({}, {1, 5, 1}).size() == 4);
    // The outline of a sphere is a closed line: each point is used twice.
    const auto round = SilhouetteFinder(make_sphere()).find({}, {3, 2, 6});
    CHECK(round.size() > 20);
    for (const auto& [a, b] : round) {
        int uses = 0;
        for (const auto& [c, d] : round) {
            uses += (a == c ? 1 : 0) + (a == d ? 1 : 0);
        }
        CHECK(uses % 2 == 0);
    }
}
