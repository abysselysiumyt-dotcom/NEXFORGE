// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/poly_mesh.hpp"

#include <set>

// The modeling tools. Each takes a mesh and gives a new one, and changes nothing else. All
// lengths are in the space of the mesh.
namespace nf::geometry {

using PointSet = std::set<std::uint32_t>;
using EdgeSet = std::set<Edge>;
using FaceSet = std::set<std::uint32_t>;

/// What a tool made, and what should be selected afterwards.
struct Modeled {
    PolyMesh mesh;
    PointSet points;
    EdgeSet edges;
    FaceSet faces;
    /// Where the new parts can be pulled to. Zero if there is no such direction.
    Vec3 direction;
};

// --- Making new faces

/// Copies faces and connects the copies to where they were. The copies are selected, and still
/// in the same place: move them. A closed surface can only be extruded in part.
[[nodiscard]] Result<Modeled> extrude_faces(const PolyMesh& mesh, const FaceSet& faces);
/// The same for edges at the rim of an open mesh.
[[nodiscard]] Result<Modeled> extrude_edges(const PolyMesh& mesh, const EdgeSet& edges);
/// Makes a border of this width inside faces that lie together. The inner part is selected.
[[nodiscard]] Result<Modeled> inset_faces(const PolyMesh& mesh, const FaceSet& faces, float width);
/// Replaces edges by narrow faces. Leaves out edges at a rim.
[[nodiscard]] Result<Modeled> bevel_edges(const PolyMesh& mesh, const EdgeSet& edges, float width);
/// The edges that a loop cut through this edge would cross: opposite ones in faces with four
/// corners. All point to the same side. Does not include the first twice if they form a ring.
struct EdgeRing {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
    bool closed = false;
};
[[nodiscard]] EdgeRing edge_ring(const PolyMesh& mesh, Edge start);
/// Cuts once or several times around. One cut is at `place`, from 0 to 1 along each edge.
/// More are spread evenly.
[[nodiscard]] Result<Modeled> loop_cut(const PolyMesh& mesh, Edge edge, int cuts, float place);
/// Cuts each face into one part for each corner.
[[nodiscard]] Result<Modeled> subdivide_faces(const PolyMesh& mesh, const FaceSet& faces);
/// Closes a hole, or connects any three or more points.
[[nodiscard]] Result<Modeled> fill(const PolyMesh& mesh, const PointSet& points);

// --- Taking away

/// Fail if nothing would be left.
[[nodiscard]] Result<Modeled> delete_points(const PolyMesh& mesh, const PointSet& points);
[[nodiscard]] Result<Modeled> delete_edges(const PolyMesh& mesh, const EdgeSet& edges);
[[nodiscard]] Result<Modeled> delete_faces(const PolyMesh& mesh, const FaceSet& faces);
/// Removes edges but keeps the surface: the two faces beside each become one.
[[nodiscard]] Result<Modeled> dissolve_edges(const PolyMesh& mesh, const EdgeSet& edges);
/// Makes one point out of several, in their middle.
[[nodiscard]] Result<Modeled> merge_points(const PolyMesh& mesh, const PointSet& points);
/// Merges points that are closer than this, which cleans up a mesh.
[[nodiscard]] Result<Modeled> merge_close(const PolyMesh& mesh, float distance);

// --- Other changes

/// Turns the outside of faces inwards.
[[nodiscard]] Modeled flip_faces(const PolyMesh& mesh, const FaceSet& faces);

// --- Finding

/// The line of edges that goes on straight through points with four edges, or around a rim.
[[nodiscard]] EdgeSet edge_loop(const PolyMesh& mesh, Edge start);
/// Everything that is connected to these points.
[[nodiscard]] PointSet connected(const PolyMesh& mesh, const PointSet& points);
[[nodiscard]] PointSet points_of(const PolyMesh& mesh, const FaceSet& faces);
[[nodiscard]] PointSet points_of(const EdgeSet& edges);
/// Those with all corners in the set.
[[nodiscard]] FaceSet faces_between(const PolyMesh& mesh, const PointSet& points);
[[nodiscard]] EdgeSet edges_between(const PolyMesh& mesh, const PointSet& points);

} // namespace nf::geometry
