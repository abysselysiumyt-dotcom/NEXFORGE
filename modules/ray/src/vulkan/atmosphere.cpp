// SPDX-License-Identifier: Apache-2.0
#include "vulkan/atmosphere.hpp"

#include "vulkan/scene_buffers.hpp"

#include <algorithm>
#include <cmath>

namespace nf::ray::vulkan {
namespace {

float smooth(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

} // namespace

Vec3 light_through_air(float height) {
    // Must match atmosphere.frag, which explains the numbers. Lengths are in km.
    constexpr double planet = 6360.0;
    constexpr double air_top = 6460.0;
    constexpr double from = planet + 0.05;
    // The sun is a disc, so it does not disappear at once.
    const double mu = std::clamp(static_cast<double>(height), 0.0, 1.0);
    const double whole = -from * mu + std::sqrt(from * from * (mu * mu - 1.0) + air_top * air_top);
    std::array<double, 3> depth{};
    constexpr int steps = 64;
    double last = 0.0;
    for (int i = 1; i <= steps; ++i) {
        const double part = static_cast<double>(i) / steps;
        const double t = whole * part * part;
        const double middle = 0.5 * (t + last);
        const double altitude =
            std::sqrt(from * from + middle * middle + 2.0 * from * mu * middle) - planet;
        const double rayleigh = std::exp(-altitude / 8.0);
        const double mie = 8.396e-3 * std::exp(-altitude / 1.2);
        const double ozone = std::max(1.0 - std::abs(altitude - 25.0) / 15.0, 0.0);
        const double size = t - last;
        depth[0] += (5.802e-3 * rayleigh + mie + 0.650e-3 * ozone) * size;
        depth[1] += (13.558e-3 * rayleigh + mie + 1.881e-3 * ozone) * size;
        depth[2] += (33.1e-3 * rayleigh + mie + 0.085e-3 * ozone) * size;
        last = t;
    }
    const float risen = smooth(-0.012F, 0.012F, height);
    return Vec3{static_cast<float>(std::exp(-depth[0])), static_cast<float>(std::exp(-depth[1])),
                static_cast<float>(std::exp(-depth[2]))} *
           risen;
}

float night(float sun_height) { return 1.0F - smooth(-0.21F, 0.0F, sun_height); }

std::optional<CameraRays> camera_rays(const Mat4& m) {
    const Vec4 eye = eye_from(m);
    if (eye.w < 0.5F) {
        return std::nullopt;
    }
    // Solves for the directions that end up at x, y and w = (1, 0, 0), (0, 1, 0) and
    // (0, 0, 1). Using only the turning part keeps this exact far from the origin.
    const Vec3 a{m.at(0, 0), m.at(0, 1), m.at(0, 2)};
    const Vec3 b{m.at(1, 0), m.at(1, 1), m.at(1, 2)};
    const Vec3 c{m.at(3, 0), m.at(3, 1), m.at(3, 2)};
    const float determinant = dot(a, cross(b, c));
    if (determinant == 0.0F || !std::isfinite(determinant)) {
        return std::nullopt;
    }
    const float scale = 1.0F / determinant;
    return CameraRays{
        {eye.x, eye.y, eye.z}, cross(b, c) * scale, cross(c, a) * scale, cross(a, b) * scale};
}

std::array<Cascade, cascade_count> make_cascades(const CameraRays& camera, Vec3 to_light,
                                                 std::uint32_t resolution) {
    // From high up one sees farther.
    // In steps, since every change of size makes the edges of shadows jump.
    constexpr float usual = 220.0F;
    const float wanted = std::clamp(std::abs(camera.eye.y) * 6.0F, usual, 4000.0F);
    const float farthest = usual * std::exp2(std::ceil(std::log2(wanted / usual) * 2.0F) * 0.5F);
    constexpr std::array<float, cascade_count> ends{0.045F, 0.14F, 0.38F, 1.0F};
    const Vec3 z = normalise(to_light);
    const Vec3 x = normalise(
        cross(std::abs(z.y) < 0.99F ? Vec3{0.0F, 1.0F, 0.0F} : Vec3{1.0F, 0.0F, 0.0F}, z));
    const Vec3 y = cross(z, x);
    // Forward has length 1 for a camera without zoom tricks, but nothing promises that.
    const float unit = 1.0F / length(camera.forward);
    const float spread =
        length(camera.right) * length(camera.right) + length(camera.down) * length(camera.down);

    std::array<Cascade, cascade_count> result;
    float start = 0.0F;
    for (std::size_t i = 0; i < cascade_count; ++i) {
        Cascade& cascade = result.at(i);
        const float end = farthest * ends.at(i);
        // The smallest ball around this part of what the camera sees. It does not change
        // when the camera turns.
        const float k = spread * unit * unit;
        const float middle = std::min(0.5F * (start + end) * (1.0F + k), end);
        const float to_end = end - middle;
        const float to_start = middle - start;
        const float radius = std::sqrt(
            std::max(to_end * to_end + end * end * k, to_start * to_start + start * start * k));
        // A border of a few pixels for the soft edges.
        cascade.radius = std::ceil(radius * 16.0F) / 16.0F;
        cascade.texel = 2.0F * cascade.radius / static_cast<float>(resolution - 8);
        const float half_width = cascade.texel * static_cast<float>(resolution) * 0.5F;
        const Vec3 centre = camera.eye + camera.forward * (unit * middle);
        const auto snap = [&](Vec3 axis) {
            return std::floor(dot(centre, axis) / cascade.texel) * cascade.texel;
        };
        cascade.centre = centre;
        // Things between this part and the sun also throw shadows into it.
        const float before = cascade.radius + 1500.0F;
        const float depth = before + cascade.radius;
        Mat4& m = cascade.shadow_from_world;
        const auto set_row = [&m](std::size_t row, Vec3 axis, float factor, float offset) {
            m.at(row, 0) = axis.x * factor;
            m.at(row, 1) = axis.y * factor;
            m.at(row, 2) = axis.z * factor;
            m.at(row, 3) = offset;
        };
        set_row(0, x, 1.0F / half_width, -snap(x) / half_width);
        set_row(1, y, 1.0F / half_width, -snap(y) / half_width);
        // Depth grows away from the sun, from 0 to 1.
        set_row(2, z, -1.0F / depth, (dot(centre, z) + before) / depth);
        start = end;
    }
    return result;
}

bool in_reach(const Cascade& cascade, const Mat4& world, Vec3 centre, float radius) {
    // Never less than how much the matrix can stretch something.
    float stretch = 0.0F;
    for (std::size_t column = 0; column < 3; ++column) {
        const Vec3 axis{world.at(0, column), world.at(1, column), world.at(2, column)};
        stretch += dot(axis, axis);
    }
    const float size = radius * std::sqrt(stretch);
    const Mat4& m = cascade.shadow_from_world;
    const Vec3 place = transform_point(m, transform_point(world, centre));
    const auto along = [&](std::size_t row) {
        return size * length(Vec3{m.at(row, 0), m.at(row, 1), m.at(row, 2)});
    };
    return std::abs(place.x) - along(0) <= 1.0F && std::abs(place.y) - along(1) <= 1.0F &&
           place.z + along(2) >= 0.0F && place.z - along(2) <= 1.0F;
}

} // namespace nf::ray::vulkan
