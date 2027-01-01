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
    const float columns = static_cast<float>(segments);
    for (std::uint32_t ring = 0; ring <= rings; ++ring) {
        const float down = static_cast<float>(ring) / static_cast<float>(rings);
        const bool pole = ring == 0 || ring == rings;
        // One more than there are segments, because a texture ends where it began.
        for (std::uint32_t segment = 0; segment <= segments; ++segment) {
            const float around = 2.0F * pi * static_cast<float>(segment % segments) / columns;
            Vec3 normal{0.0F, ring == 0 ? 1.0F : -1.0F, 0.0F};
            if (!pole) {
                // Rounding would otherwise leave the length slightly off 1.
                normal = normalise(Vec3{std::sin(pi * down) * std::sin(around), std::cos(pi * down),
                                        std::sin(pi * down) * std::cos(around)});
            }
            // At a pole, each triangle has the middle of its part of the texture.
            const float column = static_cast<float>(segment) + (pole ? 0.5F : 0.0F);
            // Around it is twice as far as from pole to pole.
            mesh.vertices.push_back(
                {normal * radius, normal, {1.0F, 1.0F, 1.0F}, {2.0F * column / columns, down}});
        }
    }
    const auto vertex = [&](std::uint32_t ring, std::uint32_t segment) {
        return ring * (segments + 1) + segment;
    };
    for (std::uint32_t segment = 0; segment < segments; ++segment) {
        for (std::uint32_t ring = 0; ring < rings; ++ring) {
            const std::uint32_t upper = vertex(ring, segment);
            const std::uint32_t lower = vertex(ring + 1, segment);
            if (ring + 1 < rings) {
                mesh.indices.insert(mesh.indices.end(), {upper, lower, lower + 1});
            } else {
                mesh.indices.insert(mesh.indices.end(), {upper, lower, upper + 1});
            }
            if (ring > 0 && ring + 1 < rings) {
                mesh.indices.insert(mesh.indices.end(), {upper, lower + 1, upper + 1});
            }
        }
    }
    return mesh;
}

} // namespace nf::geometry
