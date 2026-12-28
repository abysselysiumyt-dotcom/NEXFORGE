// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/math.hpp"

namespace nf {
namespace {

Vec3 column3(const Mat4& m, std::size_t column) {
    return {m.at(0, column), m.at(1, column), m.at(2, column)};
}

} // namespace

Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 result;
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 4; ++row) {
            float sum = 0.0F;
            for (std::size_t i = 0; i < 4; ++i) {
                sum += a.at(row, i) * b.at(i, column);
            }
            result.at(row, column) = sum;
        }
    }
    return result;
}

Vec4 operator*(const Mat4& m, Vec4 v) {
    const auto row = [&](std::size_t r) {
        return m.at(r, 0) * v.x + m.at(r, 1) * v.y + m.at(r, 2) * v.z + m.at(r, 3) * v.w;
    };
    return {row(0), row(1), row(2), row(3)};
}

Vec3 transform_point(const Mat4& m, Vec3 point) {
    const Vec4 v = m * Vec4{point.x, point.y, point.z, 1.0F};
    return Vec3{v.x, v.y, v.z} * (1.0F / v.w);
}

Vec3 transform_direction(const Mat4& m, Vec3 direction) {
    const Vec4 v = m * Vec4{direction.x, direction.y, direction.z, 0.0F};
    return {v.x, v.y, v.z};
}

Mat4 translation(Vec3 offset) {
    Mat4 m;
    m.at(0, 3) = offset.x;
    m.at(1, 3) = offset.y;
    m.at(2, 3) = offset.z;
    return m;
}

Mat4 scaling(Vec3 factors) {
    Mat4 m;
    m.at(0, 0) = factors.x;
    m.at(1, 1) = factors.y;
    m.at(2, 2) = factors.z;
    return m;
}

Mat4 rotation(Vec3 axis, float angle) {
    const Vec3 a = normalise(axis);
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const float t = 1.0F - c;
    Mat4 m;
    m.at(0, 0) = t * a.x * a.x + c;
    m.at(0, 1) = t * a.x * a.y - s * a.z;
    m.at(0, 2) = t * a.x * a.z + s * a.y;
    m.at(1, 0) = t * a.x * a.y + s * a.z;
    m.at(1, 1) = t * a.y * a.y + c;
    m.at(1, 2) = t * a.y * a.z - s * a.x;
    m.at(2, 0) = t * a.x * a.z - s * a.y;
    m.at(2, 1) = t * a.y * a.z + s * a.x;
    m.at(2, 2) = t * a.z * a.z + c;
    return m;
}

float determinant3(const Mat4& m) {
    return dot(column3(m, 0), cross(column3(m, 1), column3(m, 2)));
}

std::array<Vec3, 3> normal_matrix(const Mat4& m) {
    // The cofactor matrix is the inverse transpose times the determinant. The
    // size of the determinant does not matter, but its sign does.
    const Vec3 x = column3(m, 0);
    const Vec3 y = column3(m, 1);
    const Vec3 z = column3(m, 2);
    const float sign = determinant3(m) < 0.0F ? -1.0F : 1.0F;
    return {sign * cross(y, z), sign * cross(z, x), sign * cross(x, y)};
}

Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) {
    // The camera looks along its own -Z axis.
    const Vec3 back = normalise(eye - target);
    const Vec3 right = normalise(cross(up, back));
    const Vec3 camera_up = cross(back, right);
    Mat4 m;
    std::size_t row = 0;
    for (const Vec3 axis : {right, camera_up, back}) {
        m.at(row, 0) = axis.x;
        m.at(row, 1) = axis.y;
        m.at(row, 2) = axis.z;
        m.at(row, 3) = -dot(axis, eye);
        ++row;
    }
    return m;
}

Mat4 perspective(float vertical_fov, float aspect, float near_plane) {
    const float focal = 1.0F / std::tan(vertical_fov * 0.5F);
    Mat4 m;
    m.at(0, 0) = focal / aspect;
    m.at(1, 1) = -focal; // Vulkan's clip space has +Y pointing down.
    m.at(2, 2) = 0.0F;
    m.at(2, 3) = near_plane; // Depth becomes near_plane / distance.
    m.at(3, 2) = -1.0F;
    m.at(3, 3) = 0.0F;
    return m;
}

} // namespace nf
