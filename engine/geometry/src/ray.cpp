// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/ray.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace nf::geometry {
namespace {

/// Whether the ray comes near the box that contains the mesh. Never misses a hit.
bool may_hit(const Ray& ray, const std::vector<Vec3>& positions) {
    constexpr float infinity = std::numeric_limits<float>::infinity();
    Vec3 min{infinity, infinity, infinity};
    Vec3 max{-infinity, -infinity, -infinity};
    for (const Vec3 p : positions) {
        min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }
    // A sphere around the box: simple, and safe for flat meshes.
    const Vec3 centre = (min + max) * 0.5F;
    const float radius = length(max - min) * 0.5F * 1.001F + 1e-4F;
    return length(cross(centre - ray.origin, ray.direction)) <= radius;
}

} // namespace

std::optional<float> intersect(const Ray& ray, const MeshData& mesh, const Mat4& transform,
                               bool both_sides) {
    std::vector<Vec3> positions;
    positions.reserve(mesh.vertices.size());
    for (const Vertex& vertex : mesh.vertices) {
        positions.push_back(transform_point(transform, vertex.position));
    }
    if (!may_hit(ray, positions)) {
        return std::nullopt;
    }
    const bool mirrored = determinant3(transform) < 0.0F;
    std::optional<float> nearest;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        // Moeller-Trumbore. It is done in world space, because a flattened object has no
        // object space to go to.
        const Vec3 a = positions[mesh.indices[i]];
        Vec3 ab = positions[mesh.indices[i + 1]] - a;
        Vec3 ac = positions[mesh.indices[i + 2]] - a;
        if (mirrored) {
            std::swap(ab, ac);
        }
        const Vec3 p = cross(ray.direction, ac);
        const float determinant = dot(ab, p);
        if (!(both_sides ? std::abs(determinant) > 0.0F : determinant > 0.0F)) {
            continue; // Seen from behind, or edge-on.
        }
        const Vec3 to_origin = ray.origin - a;
        const float u = dot(to_origin, p) / determinant;
        const Vec3 q = cross(to_origin, ab);
        const float v = dot(ray.direction, q) / determinant;
        const float distance = dot(ac, q) / determinant;
        if (u >= 0.0F && v >= 0.0F && u + v <= 1.0F && distance > 0.0F &&
            (!nearest || distance < *nearest)) {
            nearest = distance;
        }
    }
    return nearest;
}

std::optional<float> intersect_plane(const Ray& ray, Vec3 point, Vec3 normal) {
    const float slope = dot(ray.direction, normal);
    if (std::abs(slope) < 1e-5F) {
        return std::nullopt;
    }
    const float distance = dot(point - ray.origin, normal) / slope;
    return distance > 0.0F ? std::optional(distance) : std::nullopt;
}

std::optional<float> closest_on_line(const Ray& ray, Vec3 point, Vec3 direction) {
    const float along = dot(ray.direction, direction);
    const float denominator = 1.0F - along * along;
    if (denominator < 1e-4F) {
        return std::nullopt;
    }
    const Vec3 offset = ray.origin - point;
    return (dot(offset, direction) - dot(offset, ray.direction) * along) / denominator;
}

SilhouetteFinder::SilhouetteFinder(const MeshData& mesh) {
    // A cube has separate vertices for each face. Join them, or else every edge would
    // look like a rim.
    std::map<std::tuple<float, float, float>, std::uint32_t> known;
    std::vector<std::uint32_t> joined;
    for (const Vertex& vertex : mesh.vertices) {
        const Vec3 p = vertex.position;
        const auto [entry, is_new] =
            known.try_emplace({p.x, p.y, p.z}, static_cast<std::uint32_t>(positions_.size()));
        if (is_new) {
            positions_.push_back(p);
        }
        joined.push_back(entry->second);
    }
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> edge_of;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto triangle = static_cast<std::uint32_t>(triangles_.size());
        const Triangle t{joined[mesh.indices[i]], joined[mesh.indices[i + 1]],
                         joined[mesh.indices[i + 2]]};
        triangles_.push_back(t);
        for (const auto& [from, to] : {std::pair{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
            const auto [entry, is_new] = edge_of.try_emplace(std::minmax(from, to), edges_.size());
            if (is_new) {
                edges_.push_back({from, to, triangle, triangle});
            } else {
                edges_[entry->second].other_triangle = triangle;
            }
        }
    }
}

std::vector<std::pair<Vec3, Vec3>> SilhouetteFinder::find(const Mat4& transform, Vec3 eye) const {
    std::vector<Vec3> world;
    world.reserve(positions_.size());
    for (const Vec3 p : positions_) {
        world.push_back(transform_point(transform, p));
    }
    std::vector<bool> faces_eye;
    faces_eye.reserve(triangles_.size());
    for (const Triangle& t : triangles_) {
        // Mirroring turns all triangles around, which does not change where they differ.
        const Vec3 normal = cross(world[t.b] - world[t.a], world[t.c] - world[t.a]);
        faces_eye.push_back(dot(normal, eye - world[t.a]) > 0.0F);
    }
    std::vector<std::pair<Vec3, Vec3>> result;
    for (const Edge& edge : edges_) {
        if (edge.triangle == edge.other_triangle ||
            faces_eye[edge.triangle] != faces_eye[edge.other_triangle]) {
            result.emplace_back(world[edge.from], world[edge.to]);
        }
    }
    return result;
}

} // namespace nf::geometry
