// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "nexforge/geometry/mesh_data.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace nf::geometry {

struct Ray {
    Vec3 origin;
    Vec3 direction; ///< Length 1, so that distances along the ray are in metres.

    [[nodiscard]] Vec3 at(float distance) const { return origin + direction * distance; }
};

/// The distance to the nearest triangle of a transformed mesh. Only the sides that are
/// drawn count, so a ray passes through the back of a plane. Works for mirrored and
/// flattened objects as well. With `both_sides`, backs count too.
[[nodiscard]] std::optional<float> intersect(const Ray& ray, const MeshData& mesh,
                                             const Mat4& transform, bool both_sides = false);

/// The distance at which the ray meets a plane. Nothing if it runs along the plane or
/// the plane is behind the origin.
[[nodiscard]] std::optional<float> intersect_plane(const Ray& ray, Vec3 point, Vec3 normal);

/// How far along the line from `point` in `direction` (of length 1) the ray comes closest.
/// Nothing if both are nearly parallel, since the answer would jump around then.
[[nodiscard]] std::optional<float> closest_on_line(const Ray& ray, Vec3 point, Vec3 direction);

/// Finds the edges of a mesh that make up its outline.
class SilhouetteFinder {
  public:
    explicit SilhouetteFinder(const MeshData& mesh);

    /// The outline edges in world space, for a viewer at `eye`.
    [[nodiscard]] std::vector<std::pair<Vec3, Vec3>> find(const Mat4& transform, Vec3 eye) const;

  private:
    struct Triangle {
        std::uint32_t a, b, c;
    };
    struct Edge {
        std::uint32_t from, to;
        std::uint32_t triangle;
        std::uint32_t other_triangle; ///< The same as `triangle` at the rim of an open mesh.
    };
    std::vector<Vec3> positions_; ///< Without duplicates.
    std::vector<Triangle> triangles_;
    std::vector<Edge> edges_;
};

} // namespace nf::geometry
