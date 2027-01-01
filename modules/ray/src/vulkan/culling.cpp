// SPDX-License-Identifier: Apache-2.0
#include "vulkan/culling.hpp"

#include <cmath>

namespace nf::ray::vulkan {

Ball transformed(const Ball& ball, const Mat4& matrix) {
    // Never less than how much the matrix can stretch something.
    float stretch = 0.0F;
    for (std::size_t column = 0; column < 3; ++column) {
        const Vec3 axis{matrix.at(0, column), matrix.at(1, column), matrix.at(2, column)};
        stretch += dot(axis, axis);
    }
    return {transform_point(matrix, ball.centre), ball.radius * std::sqrt(stretch)};
}

bool in_view(const Mat4& m, const Ball& ball) {
    if (std::isinf(ball.radius)) {
        return true; // And not the result of 0 times infinity.
    }
    // The GPU keeps points with -w <= x <= w, -w <= y <= w and 0 <= z <= w. Each of these is a
    // plane in the world.
    const auto row = [&m](std::size_t i) {
        return Vec4{m.at(i, 0), m.at(i, 1), m.at(i, 2), m.at(i, 3)};
    };
    const Vec4 x = row(0);
    const Vec4 y = row(1);
    const Vec4 z = row(2);
    const Vec4 w = row(3);
    const auto inside = [&ball](const Vec4& plane, const Vec4& other, float sign) {
        const Vec3 normal{plane.x + sign * other.x, plane.y + sign * other.y,
                          plane.z + sign * other.z};
        const float distance = plane.w + sign * other.w;
        return dot(normal, ball.centre) + distance >= -ball.radius * length(normal);
    };
    return inside(w, x, 1.0F) && inside(w, x, -1.0F) && inside(w, y, 1.0F) && inside(w, y, -1.0F) &&
           inside(z, w, 0.0F) && inside(w, z, -1.0F);
}

} // namespace nf::ray::vulkan
