// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/orbit_camera.hpp"
#include "vulkan/culling.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <random>

using namespace nf;
using namespace nf::ray::vulkan;

namespace {

/// As the GPU does it.
bool point_in_view(const Mat4& m, Vec3 p) {
    const auto row = [&](std::size_t i) {
        return m.at(i, 0) * p.x + m.at(i, 1) * p.y + m.at(i, 2) * p.z + m.at(i, 3);
    };
    const float w = row(3);
    return std::abs(row(0)) <= w && std::abs(row(1)) <= w && row(2) >= 0.0F && row(2) <= w;
}

} // namespace

TEST_CASE("Nothing that can be seen is left out, and most of the rest is") {
    std::mt19937 random(7);
    const auto number = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    int outside = 0;
    int left_out = 0;
    int seen = 0;
    for (int i = 0; i < 20000; ++i) {
        const scene::OrbitCamera camera({number(-5, 5), number(-5, 5), number(-5, 5)},
                                        number(1, 30), number(-3, 3), number(-1.4F, 1.4F));
        const Mat4 view = camera.view_projection(number(0.4F, 3.0F));
        const Ball ball{{number(-40, 40), number(-40, 40), number(-40, 40)}, number(0.1F, 8.0F)};
        bool any = false;
        for (int p = 0; p < 40; ++p) {
            const Vec3 way = normalise(Vec3{number(-1, 1), number(-1, 1), number(-1, 1)});
            any |= point_in_view(view, ball.centre + way * (ball.radius * number(0, 1)));
        }
        if (any) {
            ++seen;
            REQUIRE(in_view(view, ball));
        } else {
            ++outside;
            left_out += in_view(view, ball) ? 0 : 1;
        }
    }
    CHECK(seen > 1000);
    CHECK(static_cast<double>(left_out) > 0.85 * outside);
}

TEST_CASE("Things behind the camera and beside the picture are not in view") {
    const Mat4 view =
        perspective(radians(60.0F), 1.0F, 0.1F) * look_at({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    CHECK(in_view(view, {{0, 0, 0}, 1}));
    CHECK(in_view(view, {{0, 0, -100000}, 1})); // Far away is no reason.
    CHECK_FALSE(in_view(view, {{0, 0, 8}, 1}));
    CHECK(in_view(view, {{0, 0, 8}, 4})); // Reaches around the camera.
    CHECK_FALSE(in_view(view, {{8, 0, 0}, 1}));
    CHECK_FALSE(in_view(view, {{0, -8, 0}, 1}));
    CHECK(in_view({}, {{0.5F, 0.5F, 0.5F}, 0.1F})); // No camera at all.
    CHECK_FALSE(in_view({}, {{1.5F, 0.5F, 0.5F}, 0.1F}));
}

TEST_CASE("A ball stays around something that is moved, turned and stretched") {
    const Mat4 matrix =
        translation({1, 2, 3}) * rotation(Vec3{0, 1, 0}, 0.7F) * scaling({5, 0.1F, 1});
    const Ball ball = transformed({{0.5F, 0, 0}, 2}, matrix);
    std::mt19937 random(3);
    std::uniform_real_distribution<float> number(-1, 1);
    for (int i = 0; i < 1000; ++i) {
        const Vec3 way = normalise(Vec3{number(random), number(random), number(random)});
        const Vec3 point = transform_point(matrix, Vec3{0.5F, 0, 0} + way * 2.0F);
        CHECK(length(point - ball.centre) <= ball.radius * 1.0001F);
    }
}
