// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/transform.hpp"

#include <cmath>

namespace nf::scene {

Mat4 Transform::matrix() const {
    return translation(position) * nf::rotation(rotation) * scaling(scale);
}

bool Transform::valid() const {
    // A comparison with NaN is false, so this rejects those as well.
    return is_finite(position) && is_finite(scale) && std::abs(length(rotation) - 1.0F) < 1e-3F;
}

std::optional<Transform> decompose(const Mat4& m) {
    const auto column = [&m](std::size_t c) { return Vec3{m.at(0, c), m.at(1, c), m.at(2, c)}; };
    // Make the axes perpendicular one after the other. What is removed is shear.
    const Vec3 x = column(0);
    const float scale_x = length(x);
    const Vec3 axis_x = x * (1.0F / scale_x);
    const Vec3 y = column(1) - axis_x * dot(column(1), axis_x);
    const float scale_y = length(y);
    const Vec3 axis_y = y * (1.0F / scale_y);
    const Vec3 axis_z = cross(axis_x, axis_y);
    const float scale_z = dot(column(2), axis_z);

    const Transform result{
        column(3), quat_from_axes(axis_x, axis_y, axis_z), {scale_x, scale_y, scale_z}};
    // Dividing by a zero scale above gives numbers that valid() rejects.
    if (!result.valid() || scale_x == 0.0F || scale_y == 0.0F || scale_z == 0.0F) {
        return std::nullopt;
    }
    return result;
}

} // namespace nf::scene
