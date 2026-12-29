// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/primitives.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace nf::geometry {
namespace {

/// Adds a rectangle around `centre`. It faces the direction cross(right, up).
void add_quad(MeshData& mesh, Vec3 centre, Vec3 right, Vec3 up) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    const Vec3 normal = normalise(cross(right, up));
    constexpr Vec3 white{1.0F, 1.0F, 1.0F};
    mesh.vertices.push_back({centre - right - up, normal, white, {0.0F, 1.0F}});
    mesh.vertices.push_back({centre + right - up, normal, white, {1.0F, 1.0F}});
    mesh.vertices.push_back({centre + right + up, normal, white, {1.0F, 0.0F}});
    mesh.vertices.push_back({centre - right + up, normal, white, {0.0F, 0.0F}});
    for (const std::uint32_t offset : {0U, 1U, 2U, 0U, 2U, 3U}) {
        mesh.indices.push_back(first + offset);
    }
}

} // namespace

MeshData make_cube(float size) {
    const float h = size * 0.5F;
    const Vec3 x{h, 0.0F, 0.0F};
    const Vec3 y{0.0F, h, 0.0F};
    const Vec3 z{0.0F, 0.0F, h};
    MeshData mesh;
    add_quad(mesh, x, -z, y);
    add_quad(mesh, -x, z, y);
    add_quad(mesh, y, x, -z);
    add_quad(mesh, -y, x, z);
    add_quad(mesh, z, x, y);
    add_quad(mesh, -z, -x, y);
    return mesh;
}

MeshData make_plane(float width, float depth) {
    MeshData mesh;
    add_quad(mesh, {}, {width * 0.5F, 0.0F, 0.0F}, {0.0F, 0.0F, -depth * 0.5F});
    return mesh;
}

MeshData make_sphere(float radius, std::uint32_t segments, std::uint32_t rings) {
    segments = std::max(segments, 3U);
    rings = std::max(rings, 2U);
    constexpr float pi = std::numbers::pi_v<float>;

    MeshData mesh;
    const auto add_vertex = [&](Vec3 normal) {
        mesh.vertices.push_back({normal * radius, normal});
    };
    add_vertex({0.0F, 1.0F, 0.0F});
    for (std::uint32_t ring = 1; ring < rings; ++ring) {
        const float polar = pi * static_cast<float>(ring) / static_cast<float>(rings);
        for (std::uint32_t segment = 0; segment < segments; ++segment) {
            const float around =
                2.0F * pi * static_cast<float>(segment) / static_cast<float>(segments);
            // Rounding would otherwise leave the length slightly off 1.
            add_vertex(normalise(Vec3{std::sin(polar) * std::sin(around), std::cos(polar),
                                      std::sin(polar) * std::cos(around)}));
        }
    }
    add_vertex({0.0F, -1.0F, 0.0F});

    const std::uint32_t top = 0;
    const auto bottom = static_cast<std::uint32_t>(mesh.vertices.size() - 1);
    // Rings are numbered from 1. The last segment joins up with the first.
    const auto vertex = [&](std::uint32_t ring, std::uint32_t segment) {
        return 1 + (ring - 1) * segments + segment % segments;
    };
    const auto add_triangle = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        mesh.indices.insert(mesh.indices.end(), {a, b, c});
    };
    for (std::uint32_t segment = 0; segment < segments; ++segment) {
        add_triangle(top, vertex(1, segment), vertex(1, segment + 1));
        for (std::uint32_t ring = 1; ring + 1 < rings; ++ring) {
            const std::uint32_t upper_left = vertex(ring, segment);
            const std::uint32_t upper_right = vertex(ring, segment + 1);
            const std::uint32_t lower_left = vertex(ring + 1, segment);
            const std::uint32_t lower_right = vertex(ring + 1, segment + 1);
            add_triangle(upper_left, lower_left, lower_right);
            add_triangle(upper_left, lower_right, upper_right);
        }
        add_triangle(vertex(rings - 1, segment), bottom, vertex(rings - 1, segment + 1));
    }
    return mesh;
}

} // namespace nf::geometry
