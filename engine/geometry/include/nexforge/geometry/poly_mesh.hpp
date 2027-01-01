// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/mesh_data.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Meshes as people model them: points that are shared, and faces with any number of corners.
namespace nf::geometry {

struct PolyMesh {
    std::vector<Vec3> points;
    /// Each lists its points counter-clockwise, as seen from outside.
    std::vector<std::vector<std::uint32_t>> faces;

    friend bool operator==(const PolyMesh&, const PolyMesh&) = default;
};

/// More than this is refused, so that damaged files cannot fill the memory.
inline constexpr std::size_t max_mesh_points = 1'000'000;

/// Checks that there are faces, that each has three or more different points which exist,
/// and that all numbers are finite.
[[nodiscard]] Status validate(const PolyMesh& mesh);

/// An edge between two points. `a` is the smaller number.
struct Edge {
    std::uint32_t a = 0;
    std::uint32_t b = 0;

    Edge() = default;
    Edge(std::uint32_t p, std::uint32_t q) : a(p < q ? p : q), b(p < q ? q : p) {}
    friend auto operator<=>(const Edge&, const Edge&) = default;
};

/// All edges of a mesh and the faces beside them.
class EdgeMap {
  public:
    explicit EdgeMap(const PolyMesh& mesh);

    struct Entry {
        Edge edge;
        /// The faces that use it. More than two only where a mesh is not a clean surface.
        std::vector<std::uint32_t> faces;
    };
    /// In order.
    [[nodiscard]] std::span<const Entry> all() const { return entries_; }
    /// Null if no face has this edge.
    [[nodiscard]] const Entry* find(Edge edge) const;

  private:
    std::vector<Entry> entries_;
};

/// Points to the outside. Not of length 1: its length is twice the area.
[[nodiscard]] Vec3 face_area_normal(const PolyMesh& mesh, std::uint32_t face);
/// The same with length 1, or up if the face has no area.
[[nodiscard]] Vec3 face_normal(const PolyMesh& mesh, std::uint32_t face);
[[nodiscard]] Vec3 face_centre(const PolyMesh& mesh, std::uint32_t face);

/// Cuts a face into triangles. The result has indices into the points of the mesh. Works for
/// faces with dents.
[[nodiscard]] std::vector<std::uint32_t> triangulate(const PolyMesh& mesh, std::uint32_t face);

/// What the renderer draws. With `smooth`, edges look round unless they are sharper than
/// about 50 degrees. `origins` gets the number of the point that each vertex comes from.
[[nodiscard]] MeshData to_mesh_data(const PolyMesh& mesh, bool smooth,
                                    std::vector<std::uint32_t>* origins = nullptr);

/// Makes the mesh rounder and finer: a Catmull-Clark subdivision surface. Every level has
/// about four times as many faces.
[[nodiscard]] PolyMesh rounded(const PolyMesh& mesh, int levels);
/// How many faces rounded() would give.
[[nodiscard]] std::size_t rounded_face_count(const PolyMesh& mesh, int levels);

// Shapes to start from. All are about one metre large and centred.
[[nodiscard]] PolyMesh poly_cube();
[[nodiscard]] PolyMesh poly_plane();
[[nodiscard]] PolyMesh poly_sphere(std::uint32_t segments = 24, std::uint32_t rings = 12);
[[nodiscard]] PolyMesh poly_cylinder(std::uint32_t segments = 24);
[[nodiscard]] PolyMesh poly_cone(std::uint32_t segments = 24);
/// A ring like a tyre, lying flat.
[[nodiscard]] PolyMesh poly_ring(std::uint32_t segments = 32, std::uint32_t sides = 12);

} // namespace nf::geometry
