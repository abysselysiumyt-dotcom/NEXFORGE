// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/poly_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>

namespace nf::geometry {
namespace {

using Index = std::uint32_t;

float cross2(Vec2 a, Vec2 b, Vec2 c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

/// Two directions that lie in the plane with this normal, so that u x v = normal.
std::array<Vec3, 2> plane_axes(Vec3 normal) {
    const Vec3 other = std::abs(normal.x) < 0.8F ? Vec3{1.0F, 0.0F, 0.0F} : Vec3{0.0F, 1.0F, 0.0F};
    const Vec3 u = normalise(cross(other, normal));
    return {u, cross(normal, u)};
}

} // namespace

Status validate(const PolyMesh& mesh) {
    if (mesh.points.empty() || mesh.faces.empty()) {
        return make_error(ErrorCode::InvalidArgument, "The mesh has no faces");
    }
    if (mesh.points.size() > max_mesh_points || mesh.faces.size() > 2 * max_mesh_points) {
        return make_error(ErrorCode::InvalidArgument, "The mesh has more than {} points",
                          max_mesh_points);
    }
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        if (!is_finite(mesh.points[i])) {
            return make_error(ErrorCode::InvalidArgument,
                              "Point {} of the mesh has numbers that are not finite", i);
        }
    }
    std::vector<Index> sorted;
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        const auto& face = mesh.faces[i];
        if (face.size() < 3) {
            return make_error(ErrorCode::InvalidArgument,
                              "Face {} of the mesh has fewer than three corners", i);
        }
        sorted = face;
        std::ranges::sort(sorted);
        if (sorted.back() >= mesh.points.size()) {
            return make_error(ErrorCode::InvalidArgument,
                              "Face {} of the mesh uses point {}, which does not exist", i,
                              sorted.back());
        }
        if (std::ranges::adjacent_find(sorted) != sorted.end()) {
            return make_error(ErrorCode::InvalidArgument,
                              "Face {} of the mesh uses the same point twice", i);
        }
    }
    return {};
}

EdgeMap::EdgeMap(const PolyMesh& mesh) {
    std::vector<std::pair<Edge, Index>> uses;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            uses.emplace_back(Edge(face[i], face[(i + 1) % face.size()]), f);
        }
    }
    std::ranges::sort(uses);
    for (const auto& [edge, face] : uses) {
        if (entries_.empty() || entries_.back().edge != edge) {
            entries_.push_back({edge, {}});
        }
        entries_.back().faces.push_back(face);
    }
}

const EdgeMap::Entry* EdgeMap::find(Edge edge) const {
    const auto found = std::ranges::lower_bound(entries_, edge, {}, &Entry::edge);
    return found != entries_.end() && found->edge == edge ? &*found : nullptr;
}

Vec3 face_area_normal(const PolyMesh& mesh, Index face) {
    const auto& corners = mesh.faces[face];
    const Vec3 origin = mesh.points[corners[0]];
    Vec3 sum;
    for (std::size_t i = 1; i + 1 < corners.size(); ++i) {
        sum = sum + cross(mesh.points[corners[i]] - origin, mesh.points[corners[i + 1]] - origin);
    }
    return sum;
}

Vec3 face_normal(const PolyMesh& mesh, Index face) {
    const Vec3 normal = face_area_normal(mesh, face);
    const float size = length(normal);
    return size > 1e-20F ? normal * (1.0F / size) : Vec3{0.0F, 1.0F, 0.0F};
}

Vec3 face_centre(const PolyMesh& mesh, Index face) {
    Vec3 sum;
    for (const Index p : mesh.faces[face]) {
        sum = sum + mesh.points[p];
    }
    return sum * (1.0F / static_cast<float>(mesh.faces[face].size()));
}

std::vector<Index> triangulate(const PolyMesh& mesh, Index face) {
    const auto& corners = mesh.faces[face];
    if (corners.size() == 3) {
        return corners;
    }
    // Look at the face from above, where it is a flat drawing.
    const auto [u, v] = plane_axes(face_normal(mesh, face));
    std::vector<Vec2> flat;
    flat.reserve(corners.size());
    for (const Index p : corners) {
        flat.push_back({dot(mesh.points[p], u), dot(mesh.points[p], v)});
    }
    std::vector<Index> result;
    std::vector<std::size_t> left(corners.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = i;
    }
    while (left.size() > 3) {
        // Cut off the corner that makes the best triangle, and in which no other point is.
        const std::size_t n = left.size();
        std::size_t best = n;
        float best_quality = -1.0F;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t ia = left[(i + n - 1) % n];
            const std::size_t ib = left[i];
            const std::size_t ic = left[(i + 1) % n];
            const Vec2 a = flat[ia];
            const Vec2 b = flat[ib];
            const Vec2 c = flat[ic];
            const float area = cross2(a, b, c);
            if (area <= 0.0F) {
                continue;
            }
            const bool blocked = std::ranges::any_of(left, [&](std::size_t j) {
                const Vec2 p = flat[j];
                return j != ia && j != ib && j != ic && cross2(a, b, p) >= 0.0F &&
                       cross2(b, c, p) >= 0.0F && cross2(c, a, p) >= 0.0F;
            });
            const auto side = [](Vec2 p, Vec2 q) {
                return (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y);
            };
            const float quality = area / (side(a, b) + side(b, c) + side(c, a));
            if (!blocked && quality > best_quality) {
                best = i;
                best_quality = quality;
            }
        }
        if (best == n) {
            best = 1; // A face that crosses itself, or without area. Anything will do.
        }
        result.insert(result.end(), {corners[left[(best + n - 1) % n]], corners[left[best]],
                                     corners[left[(best + 1) % n]]});
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(best));
    }
    result.insert(result.end(), {corners[left[0]], corners[left[1]], corners[left[2]]});
    return result;
}

MeshData to_mesh_data(const PolyMesh& mesh, bool smooth, std::vector<Index>* origins) {
    const float sharp = std::cos(radians(50.0F));
    std::vector<Vec3> area_normals;
    std::vector<Vec3> normals;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        area_normals.push_back(face_area_normal(mesh, f));
        normals.push_back(face_normal(mesh, f));
    }
    std::vector<std::vector<Index>> faces_at(smooth ? mesh.points.size() : 0);
    for (Index f = 0; smooth && f < mesh.faces.size(); ++f) {
        for (const Index p : mesh.faces[f]) {
            faces_at[p].push_back(f);
        }
    }
    MeshData data;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        const auto& corners = mesh.faces[f];
        const Vec3 normal = normals[f];
        const auto [u, v] = plane_axes(normal);
        const auto first = static_cast<Index>(data.vertices.size());
        for (const Index p : corners) {
            Vec3 bent = normal;
            if (smooth) {
                Vec3 sum;
                for (const Index other : faces_at[p]) {
                    if (dot(normals[other], normal) >= sharp) {
                        sum = sum + area_normals[other];
                    }
                }
                bent = length(sum) > 1e-20F ? normalise(sum) : normal;
            }
            const Vec3 place = mesh.points[p];
            // One metre of surface is one copy of a texture.
            data.vertices.push_back(
                {place, bent, {1.0F, 1.0F, 1.0F}, {dot(place, u), -dot(place, v)}});
            if (origins != nullptr) {
                origins->push_back(p);
            }
        }
        for (const Index p : triangulate(mesh, f)) {
            const auto corner = std::ranges::find(corners, p) - corners.begin();
            data.indices.push_back(first + static_cast<Index>(corner));
        }
    }
    return data;
}

std::size_t rounded_face_count(const PolyMesh& mesh, int levels) {
    if (levels <= 0) {
        return mesh.faces.size();
    }
    std::size_t corners = 0;
    for (const auto& face : mesh.faces) {
        corners += face.size();
    }
    for (int level = 1; level < levels; ++level) {
        corners *= 4;
    }
    return corners;
}

PolyMesh rounded(const PolyMesh& mesh, int levels) {
    PolyMesh now = mesh;
    for (int level = 0; level < levels; ++level) {
        const EdgeMap edges(now);
        const auto points = static_cast<Index>(now.points.size());
        const auto faces = static_cast<Index>(now.faces.size());
        PolyMesh next;
        // The numbers of points stay, then come the middles of faces, then those of edges.
        next.points.resize(points);
        std::vector<Vec3> face_sum(points);
        std::vector<Vec3> edge_sum(points);
        std::vector<Vec3> border_sum(points);
        std::vector<Index> face_count(points, 0);
        std::vector<Index> edge_count(points, 0);
        std::vector<Index> border_count(points, 0);
        for (Index f = 0; f < faces; ++f) {
            const Vec3 centre = face_centre(now, f);
            next.points.push_back(centre);
            for (const Index p : now.faces[f]) {
                face_sum[p] = face_sum[p] + centre;
                ++face_count[p];
            }
        }
        for (const EdgeMap::Entry& entry : edges.all()) {
            const auto [a, b] = entry.edge;
            const Vec3 middle = (now.points[a] + now.points[b]) * 0.5F;
            const bool border = entry.faces.size() != 2;
            next.points.push_back(border ? middle
                                         : (now.points[a] + now.points[b] +
                                            next.points[points + entry.faces[0]] +
                                            next.points[points + entry.faces[1]]) *
                                               0.25F);
            for (const Index p : {a, b}) {
                edge_sum[p] = edge_sum[p] + middle;
                ++edge_count[p];
                if (border) {
                    border_sum[p] = border_sum[p] + middle;
                    ++border_count[p];
                }
            }
        }
        for (Index p = 0; p < points; ++p) {
            const Vec3 old = now.points[p];
            if (face_count[p] == 0) {
                next.points[p] = old;
            } else if (border_count[p] > 0) {
                // The rim is a curve of its own. Points where several rims meet stay.
                next.points[p] = border_count[p] == 2 ? border_sum[p] * 0.25F + old * 0.5F : old;
            } else {
                const auto n = static_cast<float>(face_count[p]);
                next.points[p] =
                    (face_sum[p] * (1.0F / n) +
                     edge_sum[p] * (2.0F / static_cast<float>(edge_count[p])) + old * (n - 3.0F)) *
                    (1.0F / n);
            }
        }
        const auto edge_point = [&](Index a, Index b) {
            const auto index = edges.find(Edge(a, b)) - edges.all().data();
            return points + faces + static_cast<Index>(index);
        };
        for (Index f = 0; f < faces; ++f) {
            const auto& corners = now.faces[f];
            const std::size_t n = corners.size();
            for (std::size_t i = 0; i < n; ++i) {
                next.faces.push_back({corners[i], edge_point(corners[i], corners[(i + 1) % n]),
                                      points + f,
                                      edge_point(corners[(i + n - 1) % n], corners[i])});
            }
        }
        now = std::move(next);
    }
    return now;
}

PolyMesh poly_cube() {
    PolyMesh mesh;
    for (Index i = 0; i < 8; ++i) {
        mesh.points.push_back({(i & 1U) != 0 ? 0.5F : -0.5F, (i & 2U) != 0 ? 0.5F : -0.5F,
                               (i & 4U) != 0 ? 0.5F : -0.5F});
    }
    mesh.faces = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7},
                  {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
    return mesh;
}

PolyMesh poly_plane() {
    return {{{-0.5F, 0.0F, 0.5F}, {0.5F, 0.0F, 0.5F}, {0.5F, 0.0F, -0.5F}, {-0.5F, 0.0F, -0.5F}},
            {{0, 1, 2, 3}}};
}

namespace {

/// A point on a circle around Y. Counter-clockwise from above.
Vec3 around(Index i, Index count, float radius, float height) {
    const float angle =
        2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(count);
    return {radius * std::sin(angle), height, radius * std::cos(angle)};
}

/// Adds the faces between two circles of points, of which `low` is below.
void add_band(PolyMesh& mesh, Index low, Index high, Index segments) {
    for (Index i = 0; i < segments; ++i) {
        const Index next = (i + 1) % segments;
        mesh.faces.push_back({low + i, low + next, high + next, high + i});
    }
}

std::vector<Index> circle(Index first, Index count, bool up) {
    std::vector<Index> face;
    for (Index i = 0; i < count; ++i) {
        face.push_back(first + (up ? i : count - 1 - i));
    }
    return face;
}

} // namespace

PolyMesh poly_sphere(Index segments, Index rings) {
    segments = std::max(segments, 3U);
    rings = std::max(rings, 2U);
    PolyMesh mesh;
    mesh.points.push_back({0.0F, -0.5F, 0.0F});
    for (Index ring = 1; ring < rings; ++ring) {
        const float angle =
            std::numbers::pi_v<float> * static_cast<float>(ring) / static_cast<float>(rings);
        for (Index i = 0; i < segments; ++i) {
            mesh.points.push_back(
                around(i, segments, 0.5F * std::sin(angle), -0.5F * std::cos(angle)));
        }
    }
    const auto top = static_cast<Index>(mesh.points.size());
    mesh.points.push_back({0.0F, 0.5F, 0.0F});
    const Index last = 1 + (rings - 2) * segments;
    for (Index i = 0; i < segments; ++i) {
        const Index next = (i + 1) % segments;
        mesh.faces.push_back({0, 1 + next, 1 + i});
        mesh.faces.push_back({last + i, last + next, top});
    }
    for (Index ring = 0; ring + 2 < rings; ++ring) {
        add_band(mesh, 1 + ring * segments, 1 + (ring + 1) * segments, segments);
    }
    return mesh;
}

PolyMesh poly_cylinder(Index segments) {
    segments = std::max(segments, 3U);
    PolyMesh mesh;
    for (const float height : {-0.5F, 0.5F}) {
        for (Index i = 0; i < segments; ++i) {
            mesh.points.push_back(around(i, segments, 0.5F, height));
        }
    }
    add_band(mesh, 0, segments, segments);
    mesh.faces.push_back(circle(0, segments, false));
    mesh.faces.push_back(circle(segments, segments, true));
    return mesh;
}

PolyMesh poly_cone(Index segments) {
    segments = std::max(segments, 3U);
    PolyMesh mesh;
    for (Index i = 0; i < segments; ++i) {
        mesh.points.push_back(around(i, segments, 0.5F, -0.5F));
    }
    mesh.points.push_back({0.0F, 0.5F, 0.0F});
    for (Index i = 0; i < segments; ++i) {
        mesh.faces.push_back({i, (i + 1) % segments, segments});
    }
    mesh.faces.push_back(circle(0, segments, false));
    return mesh;
}

PolyMesh poly_ring(Index segments, Index sides) {
    segments = std::max(segments, 3U);
    sides = std::max(sides, 3U);
    constexpr float thickness = 0.14F;
    constexpr float radius = 0.5F - thickness;
    PolyMesh mesh;
    for (Index side = 0; side < sides; ++side) {
        const float angle =
            2.0F * std::numbers::pi_v<float> * static_cast<float>(side) / static_cast<float>(sides);
        for (Index i = 0; i < segments; ++i) {
            mesh.points.push_back(around(i, segments, radius + thickness * std::cos(angle),
                                         thickness * std::sin(angle)));
        }
    }
    for (Index side = 0; side < sides; ++side) {
        add_band(mesh, side * segments, (side + 1) % sides * segments, segments);
    }
    return mesh;
}

} // namespace nf::geometry
