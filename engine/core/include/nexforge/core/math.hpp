// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>

// NEXFORGE conventions, used everywhere:
//   * World space is right-handed: +X right, +Y up, +Z towards the viewer.
//   * One unit is one metre. Angles are in radians.
//   * Vectors are columns, so `a * b * v` applies b first.
//   * Matrices are stored column by column, as shaders expect.
//   * Triangles are counter-clockwise when seen from outside.
//   * Depth is reversed: 1 at the near plane, 0 at infinity.
namespace nf {

struct Vec2 {
    float x = 0.0F;
    float y = 0.0F;

    friend constexpr bool operator==(const Vec2&, const Vec2&) = default;
};

struct Vec3 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;

    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
    friend constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend constexpr Vec3 operator-(Vec3 v) { return {-v.x, -v.y, -v.z}; }
    friend constexpr Vec3 operator*(Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
    friend constexpr Vec3 operator*(float s, Vec3 v) { return v * s; }
};

[[nodiscard]] constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

[[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }

/// The vector must not have length zero.
[[nodiscard]] inline Vec3 normalise(Vec3 v) { return v * (1.0F / length(v)); }

[[nodiscard]] inline bool is_finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] constexpr float radians(float degrees) {
    return degrees * std::numbers::pi_v<float> / 180.0F;
}

struct Vec4 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 0.0F;

    friend constexpr bool operator==(const Vec4&, const Vec4&) = default;
};

/// 4x4 matrix. The default is the identity.
struct Mat4 {
    std::array<float, 16> elements{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    [[nodiscard]] constexpr float& at(std::size_t row, std::size_t column) {
        return elements[column * 4 + row];
    }
    [[nodiscard]] constexpr float at(std::size_t row, std::size_t column) const {
        return elements[column * 4 + row];
    }

    friend constexpr bool operator==(const Mat4&, const Mat4&) = default;
};

[[nodiscard]] Mat4 operator*(const Mat4& a, const Mat4& b);
[[nodiscard]] Vec4 operator*(const Mat4& m, Vec4 v);

/// Applies the matrix to a position. Divides by w, so projections work too.
[[nodiscard]] Vec3 transform_point(const Mat4& m, Vec3 point);
/// Applies the matrix to a direction, ignoring translation.
[[nodiscard]] Vec3 transform_direction(const Mat4& m, Vec3 direction);

[[nodiscard]] Mat4 translation(Vec3 offset);
[[nodiscard]] Mat4 scaling(Vec3 factors);
/// Counter-clockwise when the axis points at the viewer. The axis need not have
/// length 1 but must not have length 0.
[[nodiscard]] Mat4 rotation(Vec3 axis, float angle);

/// A rotation. The default does nothing. Rotations have length 1.
struct Quat {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 1.0F;

    friend constexpr bool operator==(const Quat&, const Quat&) = default;
};

/// Applies b first, like matrices.
[[nodiscard]] Quat operator*(Quat a, Quat b);
[[nodiscard]] float length(Quat q);
/// The quaternion must not have length zero.
[[nodiscard]] Quat normalise(Quat q);
/// Counter-clockwise when the axis, which must not have length 0, points at the viewer.
[[nodiscard]] Quat axis_angle(Vec3 axis, float angle);
/// The rotation that turns X, Y and Z into these directions, which must be
/// perpendicular, right-handed and of length 1.
[[nodiscard]] Quat quat_from_axes(Vec3 x, Vec3 y, Vec3 z);
/// Tolerates a quaternion whose length is not exactly 1.
[[nodiscard]] Mat4 rotation(Quat q);

/// Turns by z around the Z axis, then by x around X, then by y around Y. For a camera
/// or a person these are roll, pitch and yaw.
[[nodiscard]] Quat quat_from_euler(Vec3 angles);
/// Undoes quat_from_euler(). Many angles give the same rotation; this returns X from
/// -90 to 90 degrees and the others from -180 to 180.
[[nodiscard]] Vec3 euler_from_quat(Quat q);

/// Conversions between linear light and the sRGB values that people pick colours with.
[[nodiscard]] Vec3 srgb_from_linear(Vec3 colour);
[[nodiscard]] Vec3 linear_from_srgb(Vec3 colour);

/// Inverse of a matrix made of translation, rotation, scale and shear. Returns
/// nothing when there is none, because an axis is scaled to zero.
[[nodiscard]] std::optional<Mat4> affine_inverse(const Mat4& m);

/// Determinant of the upper left 3x3 part. Negative when the matrix mirrors.
[[nodiscard]] float determinant3(const Mat4& m);

/// The 3x3 matrix for normals, as columns. Results need normalising. Unlike an
/// inverse, this is also defined for matrices that flatten an axis.
[[nodiscard]] std::array<Vec3, 3> normal_matrix(const Mat4& m);

/// World to view space, looking from `eye` to `target`. The view direction must
/// not be parallel to `up`.
[[nodiscard]] Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up);

/// View to Vulkan clip space, with reversed depth and no far plane.
/// `aspect` is width divided by height.
[[nodiscard]] Mat4 perspective(float vertical_fov, float aspect, float near_plane);

} // namespace nf
