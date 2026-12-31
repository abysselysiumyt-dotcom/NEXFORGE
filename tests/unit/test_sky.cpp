// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/sky.hpp"
#include "vulkan/atmosphere.hpp"

#include "nexforge/scene/orbit_camera.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace nf;
using namespace nf::ray::vulkan;
using doctest::Approx;

namespace {

scene::Entity named(const scene::Scene& scene, const std::string& name) {
    scene::Entity found;
    scene.visit([&](scene::Entity e, const Mat4&) { found = scene.name(e) == name ? e : found; });
    return found;
}

/// Where a light is in the sky.
Vec3 direction_to(const scene::Scene& scene, const std::string& name) {
    return normalise(transform_direction(scene.world_matrix(named(scene, name)), {0, 0, 1}));
}

} // namespace

TEST_CASE("The rotation of a sky is its time of day") {
    for (const float hours : {0.0F, 0.5F, 6.0F, 9.5F, 12.0F, 15.5F, 18.0F, 23.9F}) {
        CAPTURE(hours);
        const Quat q = scene::sky_rotation(hours);
        CHECK(length(q) == Approx(1.0F));
        CHECK(scene::time_of_day(q) == Approx(hours).epsilon(0.001));
        CHECK(scene::time_of_day({-q.x, -q.y, -q.z, -q.w}) == Approx(hours).epsilon(0.001));
    }
    CHECK(scene::time_of_day(scene::sky_rotation(25.0F)) == Approx(1.0F).epsilon(0.001));
}

TEST_CASE("The sun rises, is highest at noon and sets, and the moon shines at night") {
    scene::Scene scene;
    const scene::Entity sky = scene::add_sky(scene);
    CHECK(scene.size() == 5);
    const auto at = [&](float hours) {
        scene::Transform place = scene.local(sky);
        place.rotation = scene::sky_rotation(hours);
        REQUIRE(scene.set_local(sky, place).ok());
    };
    at(12.0F);
    const float noon = direction_to(scene, "Sun").y;
    CHECK(noon > 0.8F);
    at(6.0F);
    CHECK(std::abs(direction_to(scene, "Sun").y) < 1e-3F);
    CHECK(direction_to(scene, "Sun").x > 0.99F); // In the east.
    at(9.0F);
    CHECK(direction_to(scene, "Sun").y > 0.3F);
    CHECK(direction_to(scene, "Sun").y < noon);
    at(18.0F);
    CHECK(direction_to(scene, "Sun").x < -0.99F);
    at(0.0F);
    CHECK(direction_to(scene, "Sun").y < -0.8F);
    CHECK(direction_to(scene, "Moon").y > 0.5F);
    at(17.0F); // Both for a while.
    CHECK(direction_to(scene, "Sun").y > 0.1F);
    CHECK(direction_to(scene, "Moon").y > 0.1F);
}

TEST_CASE("Air swallows more light the lower the sun is, and blue before red") {
    const Vec3 high = light_through_air(1.0F);
    const Vec3 low = light_through_air(0.1F);
    CHECK(high.x > 0.85F);
    CHECK(high.x < 1.0F);
    CHECK(high.z > 0.6F);
    CHECK(low.x < high.x);
    CHECK(low.x / low.z > 2.0F * high.x / high.z);
    CHECK(length(light_through_air(-0.02F)) == 0.0F);
    CHECK(length(light_through_air(0.0F)) > 0.0F); // Half of it is still there.
    CHECK(night(0.5F) == 0.0F);
    CHECK(night(-0.5F) == 1.0F);
}

TEST_CASE("The rays of a camera go where it draws") {
    // Far from the origin too, where small errors would make the sky shake.
    for (const Vec3 target : {Vec3{0, 1, 0}, Vec3{5000.0F, 20.0F, -8000.0F}}) {
        const scene::OrbitCamera camera(target, 6.0F, 0.7F, 0.2F);
        const auto rays = camera_rays(camera.view_projection(1.5F));
        REQUIRE(rays.has_value());
        for (const Vec2 p : {Vec2{0, 0}, Vec2{-1, 1}, Vec2{0.5F, -0.25F}}) {
            const Vec3 ray = normalise(rays->right * p.x + rays->down * p.y + rays->forward);
            CHECK(length(ray - camera.ray_direction(p.x, p.y, 1.5F)) < 1e-4F);
        }
    }
    CHECK_FALSE(camera_rays(Mat4{}).has_value()); // A parallel projection.
}

TEST_CASE("Shadow pictures cover what the camera sees, near parts most sharply") {
    const scene::OrbitCamera camera({3, 1, 2}, 8.0F, 0.9F, 0.3F);
    const auto rays = camera_rays(camera.view_projection(1.7F));
    REQUIRE(rays.has_value());
    const Vec3 to_light = normalise(Vec3{0.3F, 0.8F, 0.4F});
    const auto cascades = make_cascades(*rays, to_light, 2048);
    for (std::size_t i = 1; i < cascades.size(); ++i) {
        CHECK(cascades.at(i).texel > cascades.at(i - 1).texel);
    }
    CHECK(cascades.at(0).texel < 0.02F);
    const auto covered = [&](Vec3 p) {
        for (std::size_t i = 0; i < cascades.size(); ++i) {
            const Vec3 q = transform_point(cascades.at(i).shadow_from_world, p);
            if (std::abs(q.x) < 0.985F && std::abs(q.y) < 0.985F && q.z > 0.0F && q.z < 1.0F) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    int last = 0;
    for (const float distance : {0.5F, 5.0F, 9.0F, 25.0F, 60.0F, 100.0F, 200.0F}) {
        for (const float x : {-1.0F, 0.0F, 1.0F}) {
            for (const float y : {-1.0F, 1.0F}) {
                CAPTURE(distance);
                const Vec3 direction = rays->right * x + rays->down * y + rays->forward;
                CHECK(covered(rays->eye + direction * distance) >= 0);
            }
        }
        const int now = covered(rays->eye + rays->forward * distance);
        CHECK(now >= last);
        last = now;
    }
    // Nearer to the sun means a smaller depth.
    const Mat4& m = cascades.at(0).shadow_from_world;
    CHECK(transform_point(m, to_light).z < transform_point(m, {}).z);
}

TEST_CASE("Shadows do not shimmer: pictures move by whole pixels") {
    const Vec3 to_light = normalise(Vec3{-0.5F, 0.7F, 0.2F});
    const auto place = [&](float x, float yaw) {
        const scene::OrbitCamera camera({x, 1, 0}, 8.0F, yaw, 0.3F);
        const auto cascades =
            make_cascades(*camera_rays(camera.view_projection(1.7F)), to_light, 1024);
        const Vec3 p = transform_point(cascades.at(1).shadow_from_world, {1, 0, 1});
        return Vec2{p.x * 512.0F, p.y * 512.0F};
    };
    const Vec2 first = place(0.0F, 0.5F);
    for (const auto& [x, yaw] : {std::pair{0.037F, 0.5F}, std::pair{1.41F, 0.5F},
                                 std::pair{0.0F, 0.53F}, std::pair{3.3F, 2.0F}}) {
        const Vec2 moved = place(x, yaw);
        CHECK(std::abs(std::remainder(moved.x - first.x, 1.0F)) < 0.02F);
        CHECK(std::abs(std::remainder(moved.y - first.y, 1.0F)) < 0.02F);
    }
}

TEST_CASE("Only objects that can throw a shadow into a part are drawn there") {
    const scene::OrbitCamera camera({0, 0, 0}, 8.0F, 0.0F, 0.3F);
    const auto cascades =
        make_cascades(*camera_rays(camera.view_projection(1.0F)), {0.0F, 1.0F, 0.0F}, 1024);
    const Cascade& near = cascades.at(0);
    const Vec3 middle = near.centre;
    const auto reaches = [&near](const Mat4& world, Vec3 centre) {
        return in_reach(near, transformed({centre, 0.5F}, world));
    };
    CHECK(reaches(translation(middle), {}));
    CHECK(reaches(translation(middle + Vec3{0, 300, 0}), {})); // Between it and the sun.
    CHECK_FALSE(reaches(translation(middle - Vec3{0, 300, 0}), {}));
    const Vec3 far_away = middle + Vec3{near.radius * 4.0F, 0, 0};
    CHECK_FALSE(reaches(translation(far_away), {}));
    // Unless it is large enough to get there.
    CHECK(reaches(translation(far_away) * scaling({near.radius * 9.0F, 1, 1}), {}));
    CHECK(reaches(translation(far_away), middle - far_away));
}
