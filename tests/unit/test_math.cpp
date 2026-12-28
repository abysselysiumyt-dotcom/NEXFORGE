// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/math.hpp"

#include <doctest/doctest.h>

using namespace nf;

namespace {

void check_near(Vec3 actual, Vec3 expected, float tolerance = 1e-5F) {
    CAPTURE(actual.x);
    CAPTURE(actual.y);
    CAPTURE(actual.z);
    CHECK(length(actual - expected) < tolerance);
}

constexpr Vec3 x{1.0F, 0.0F, 0.0F};
constexpr Vec3 y{0.0F, 1.0F, 0.0F};
constexpr Vec3 z{0.0F, 0.0F, 1.0F};

} // namespace

TEST_CASE("The world is right-handed") {
    CHECK(cross(x, y) == z);
    CHECK(cross(y, z) == x);
}

TEST_CASE("Rotations are counter-clockwise around the axis") {
    check_near(transform_point(rotation(z, radians(90.0F)), x), y);
    check_near(transform_point(rotation(x, radians(90.0F)), y), z);
    check_near(transform_point(rotation(y, radians(90.0F)), z), x);
    // A third of a turn around the diagonal moves each axis to the next.
    check_near(transform_point(rotation({2.0F, 2.0F, 2.0F}, radians(120.0F)), x), y);
}

TEST_CASE("Matrix products apply the right-hand matrix first") {
    const Mat4 m = translation({10.0F, 0.0F, 0.0F}) * scaling({2.0F, 3.0F, 4.0F});
    check_near(transform_point(m, {1.0F, 1.0F, 1.0F}), {12.0F, 3.0F, 4.0F});
    check_near(transform_direction(m, {1.0F, 1.0F, 1.0F}), {2.0F, 3.0F, 4.0F});
    CHECK(m * Mat4{} == m);
    CHECK(Mat4{} * m == m);
}

TEST_CASE("Opposite transforms cancel out") {
    const Vec3 axis{0.3F, -0.5F, 0.8F};
    const Vec3 offset{4.0F, -2.0F, 7.0F};
    const Mat4 there = translation(offset) * rotation(axis, 1.1F) * scaling({2.0F, 0.5F, 4.0F});
    const Mat4 back = scaling({0.5F, 2.0F, 0.25F}) * rotation(axis, -1.1F) * translation(-offset);
    const Vec3 point{1.5F, 2.5F, -3.5F};
    check_near(transform_point(back * there, point), point);
}

TEST_CASE("Transformed normals stay perpendicular to their surface") {
    for (const Vec3 factors :
         {Vec3{1.0F, 5.0F, 0.2F}, Vec3{-1.0F, 1.0F, 1.0F}, Vec3{-2.0F, -3.0F, -0.5F}}) {
        const Mat4 m = rotation({1.0F, 2.0F, 3.0F}, 0.7F) * scaling(factors);
        const Vec3 edge_a = normalise(Vec3{1.0F, -1.0F, 0.0F});
        const Vec3 edge_b = normalise(Vec3{0.0F, 1.0F, -1.0F});
        const Vec3 normal = normalise(cross(edge_a, edge_b));
        const auto columns = normal_matrix(m);
        const Vec3 result =
            normalise(columns[0] * normal.x + columns[1] * normal.y + columns[2] * normal.z);
        CHECK(std::abs(dot(result, normalise(transform_direction(m, edge_a)))) < 1e-5F);
        CHECK(std::abs(dot(result, normalise(transform_direction(m, edge_b)))) < 1e-5F);
        // It must still point to the same side, also when mirrored.
        CHECK(dot(result, transform_direction(m, normal)) > 0.0F);
    }
}

TEST_CASE("The determinant is negative for mirroring only") {
    CHECK(determinant3(scaling({2.0F, 3.0F, 4.0F})) == doctest::Approx(24.0));
    CHECK(determinant3(scaling({-1.0F, 1.0F, 1.0F})) == doctest::Approx(-1.0));
    CHECK(determinant3(rotation({1.0F, 1.0F, 0.0F}, 2.0F)) == doctest::Approx(1.0));
}

TEST_CASE("look_at puts the target straight ahead") {
    const Mat4 view = look_at({3.0F, 4.0F, 0.0F}, {}, y);
    check_near(transform_point(view, {3.0F, 4.0F, 0.0F}), {});
    check_near(transform_point(view, {}), {0.0F, 0.0F, -5.0F});
    CHECK(transform_direction(view, y).y > 0.0F);
}

TEST_CASE("perspective follows Vulkan's clip space with reversed depth") {
    const float near_plane = 0.1F;
    const Mat4 projection = perspective(radians(90.0F), 2.0F, near_plane);
    // At 90 degrees, the top edge of the view at distance 1 is 1 above the centre.
    const Vec3 top = transform_point(projection, {0.0F, 1.0F, -1.0F});
    CHECK(top.y == doctest::Approx(-1.0)); // Up on screen.
    const Vec3 right = transform_point(projection, {2.0F, 0.0F, -1.0F});
    CHECK(right.x == doctest::Approx(1.0)); // Twice as wide as high.
    CHECK(transform_point(projection, {0.0F, 0.0F, -near_plane}).z == doctest::Approx(1.0));
    CHECK(transform_point(projection, {0.0F, 0.0F, -1e6F}).z == doctest::Approx(0.0));
    CHECK(transform_point(projection, {0.0F, 0.0F, -2.0F}).z >
          transform_point(projection, {0.0F, 0.0F, -3.0F}).z);
}

TEST_CASE("Quaternions rotate like the matrices they stand for") {
    const Vec3 axis{0.2F, -0.7F, 0.4F};
    const Vec3 point{1.0F, 2.0F, 3.0F};
    for (const float angle : {0.0F, 0.5F, 3.0F, -2.0F}) {
        check_near(transform_point(rotation(axis_angle(axis, angle)), point),
                   transform_point(rotation(axis, angle), point));
    }
    const Quat a = axis_angle(x, 0.8F);
    const Quat b = axis_angle(axis, 1.9F);
    check_near(transform_point(rotation(a * b), point),
               transform_point(rotation(a) * rotation(b), point));
}

TEST_CASE("quat_from_axes undoes rotation for every kind of rotation") {
    // Half turns matter, because each uses a different branch.
    for (const Vec3 axis : {x, y, z, Vec3{1.0F, 1.0F, 1.0F}, Vec3{-0.1F, 0.9F, 0.3F}}) {
        for (const float degrees : {0.0F, 45.0F, 179.0F, 180.0F, 270.0F}) {
            const Mat4 m = rotation(axis_angle(axis, radians(degrees)));
            const Quat q = quat_from_axes(transform_direction(m, x), transform_direction(m, y),
                                          transform_direction(m, z));
            CHECK(length(q) == doctest::Approx(1.0));
            const Vec3 point{1.0F, 2.0F, 3.0F};
            check_near(transform_point(rotation(q), point), transform_point(m, point));
        }
    }
}

TEST_CASE("affine_inverse undoes a transform, or says that it cannot") {
    const Mat4 m = translation({3.0F, -1.0F, 2.0F}) * rotation({1.0F, 2.0F, 0.5F}, 0.9F) *
                   scaling({2.0F, -0.5F, 3.0F}) * rotation(z, 0.4F);
    const auto inverse = affine_inverse(m);
    REQUIRE(inverse.has_value());
    const Vec3 point{5.0F, 6.0F, 7.0F};
    check_near(transform_point(*inverse * m, point), point, 1e-4F);
    CHECK_FALSE(affine_inverse(scaling({1.0F, 0.0F, 1.0F})).has_value());
}

TEST_CASE("Euler angles describe the same rotation, also straight up and down") {
    check_near(transform_point(rotation(quat_from_euler({0.0F, radians(90.0F), 0.0F})), z), x);
    const Vec3 point{1.0F, 2.0F, 3.0F};
    for (const float a : {-180.0F, -90.0F, -30.0F, 0.0F, 45.0F, 90.0F, 170.0F}) {
        for (const float b : {-120.0F, 0.0F, 60.0F}) {
            for (const float c : {-75.0F, 0.0F, 20.0F}) {
                const Quat q = quat_from_euler({radians(a), radians(b), radians(c)});
                const Vec3 angles = euler_from_quat(q);
                CHECK(std::abs(angles.x) <= radians(90.001F));
                check_near(transform_point(rotation(quat_from_euler(angles)), point),
                           transform_point(rotation(q), point), 5e-3F);
            }
        }
    }
    // Within the normal range the angles themselves come back.
    check_near(euler_from_quat(quat_from_euler({0.5F, -1.2F, 2.0F})), {0.5F, -1.2F, 2.0F});
}

TEST_CASE("sRGB conversion has the known middle value and is reversible") {
    CHECK(srgb_from_linear({0.5F, 0.0F, 1.0F}).x * 255.0F == doctest::Approx(187.5).epsilon(0.002));
    const Vec3 colour{0.001F, 0.2F, 0.9F};
    check_near(linear_from_srgb(srgb_from_linear(colour)), colour);
}
