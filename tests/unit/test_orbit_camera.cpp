// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/orbit_camera.hpp"

#include <doctest/doctest.h>

using namespace nf;
using scene::OrbitCamera;

TEST_CASE("The camera looks at its target from the right place") {
    const OrbitCamera front({1.0F, 2.0F, 3.0F}, 5.0F, 0.0F, 0.0F);
    CHECK(length(front.position() - Vec3{1.0F, 2.0F, 8.0F}) < 1e-5F);
    const Vec3 on_screen = transform_point(front.view_projection(1.5F), front.target());
    CHECK(std::abs(on_screen.x) < 1e-5F);
    CHECK(std::abs(on_screen.y) < 1e-5F);

    const OrbitCamera side({}, 2.0F, radians(90.0F), 0.0F);
    CHECK(length(side.position() - Vec3{2.0F, 0.0F, 0.0F}) < 1e-5F);
    const OrbitCamera above({}, 2.0F, 0.0F, radians(30.0F));
    CHECK(above.position().y == doctest::Approx(1.0));
}

TEST_CASE("Orbiting keeps the distance and stops at the poles") {
    OrbitCamera camera({1.0F, 0.0F, 0.0F}, 3.0F, 0.0F, 0.0F);
    for (int i = 0; i < 1000; ++i) {
        camera.orbit(0.7F, 0.1F);
        REQUIRE(length(camera.position() - camera.target()) == doctest::Approx(3.0));
        REQUIRE(is_finite(transform_point(camera.view(), {})));
    }
    CHECK(camera.position().y < 3.0F);
    CHECK(camera.position().y > 2.99F);
    camera.orbit(0.0F, -100.0F);
    CHECK(camera.position().y < -2.99F);
}

TEST_CASE("Panning keeps the dragged point under the cursor") {
    for (const float pitch : {0.0F, 0.9F, -1.4F}) {
        OrbitCamera camera({0.0F, 1.0F, 0.0F}, 4.0F, 0.6F, pitch);
        const Vec3 point = camera.target();
        const float aspect = 1.6F;
        // A quarter of the height to the right and a tenth of it down.
        camera.pan(0.25F, 0.1F);
        const Vec3 on_screen = transform_point(camera.view_projection(aspect), point);
        // Clip space is 2 units high and wide, whatever the aspect ratio.
        CHECK(on_screen.x == doctest::Approx(2.0 * 0.25 / aspect));
        CHECK(on_screen.y == doctest::Approx(2.0 * 0.1));
    }
}

TEST_CASE("Zooming in and out by the same steps returns, and has limits") {
    OrbitCamera camera({}, 4.0F, 0.0F, 0.0F);
    camera.zoom(3.0F);
    CHECK(camera.distance() < 4.0F);
    camera.zoom(-3.0F);
    CHECK(camera.distance() == doctest::Approx(4.0));
    camera.zoom(1000.0F);
    CHECK(camera.distance() == OrbitCamera::min_distance);
    camera.zoom(-1000.0F);
    CHECK(camera.distance() == OrbitCamera::max_distance);
}

TEST_CASE("Flying goes where the camera looks, and looking keeps the camera in place") {
    OrbitCamera camera({0, 0, 0}, 4.0F, 0.0F, 0.0F); // At (0, 0, 4), looking along -Z.
    camera.fly(0, 0, 1.5F);
    CHECK(length(camera.position() - Vec3{0, 0, 2.5F}) < 1e-5F);
    camera.fly(2, 3, 0);
    CHECK(length(camera.position() - Vec3{2, 3, 2.5F}) < 1e-5F);
    CHECK(camera.distance() == 4.0F);

    const Vec3 eye = camera.position();
    camera.look(radians(90.0F), 0.0F); // To the left, now looking along -X.
    CHECK(length(camera.position() - eye) < 1e-5F);
    camera.fly(0, 0, 1);
    CHECK(length(camera.position() - (eye - Vec3{1, 0, 0})) < 1e-5F);
}
