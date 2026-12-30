// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/mesh_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <optional>

namespace nf::geometry {
namespace {

using Index = std::uint32_t;
constexpr Index none = std::numeric_limits<Index>::max();

Error nothing(const char* what) { return make_error(ErrorCode::InvalidArgument, "{}", what); }

Vec3 unit(Vec3 v) {
    const float size = length(v);
    return size > 1e-12F ? v * (1.0F / size) : Vec3{};
}

/// Removes points that no face uses, and gives the rest new numbers without gaps.
void tidy(Modeled& result) {
    std::vector<Index> renamed(result.mesh.points.size(), none);
    for (const auto& face : result.mesh.faces) {
        for (const Index p : face) {
            renamed[p] = 0;
        }
    }
    Index count = 0;
    for (std::size_t p = 0; p < renamed.size(); ++p) {
        if (renamed[p] != none) {
            renamed[p] = count;
            result.mesh.points[count++] = result.mesh.points[p];
        }
    }
    result.mesh.points.resize(count);
    for (auto& face : result.mesh.faces) {
        for (Index& p : face) {
            p = renamed[p];
        }
    }
    PointSet points;
    for (const Index p : result.points) {
        if (renamed[p] != none) {
            points.insert(renamed[p]);
        }
    }
    result.points = std::move(points);
    EdgeSet edges;
    for (const Edge& edge : result.edges) {
        if (renamed[edge.a] != none && renamed[edge.b] != none) {
            edges.insert(Edge(renamed[edge.a], renamed[edge.b]));
        }
    }
    result.edges = std::move(edges);
}

Result<Modeled> finished(Modeled result) {
    tidy(result);
    if (result.mesh.faces.empty()) {
        return nothing("Nothing would be left of the shape. Delete the object instead");
    }
    return result;
}

std::size_t next_in(const std::vector<Index>& face, std::size_t i) { return (i + 1) % face.size(); }
std::size_t last_in(const std::vector<Index>& face, std::size_t i) {
    return (i + face.size() - 1) % face.size();
}

/// The side of an edge on which its face lies, as a direction in that face.
Vec3 inwards(const PolyMesh& mesh, Index face, Index from, Index to) {
    return unit(cross(face_normal(mesh, face), mesh.points[to] - mesh.points[from]));
}

struct RimEdge {
    Index from;
    Index to;
    Index face; ///< The selected one, in which it goes from `from` to `to`.
};

/// The edges around a group of faces.
std::vector<RimEdge> rim_of(const PolyMesh& mesh, const FaceSet& faces) {
    std::map<Edge, int> uses;
    for (const Index f : faces) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            ++uses[Edge(face[i], face[next_in(face, i)])];
        }
    }
    std::vector<RimEdge> rim;
    for (const Index f : faces) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Index to = face[next_in(face, i)];
            if (uses[Edge(face[i], to)] == 1) {
                rim.push_back({face[i], to, f});
            }
        }
    }
    return rim;
}

bool known(const PolyMesh& mesh, const FaceSet& faces) {
    return faces.empty() || *faces.rbegin() < mesh.faces.size();
}
bool known_points(const PolyMesh& mesh, const PointSet& points) {
    return points.empty() || *points.rbegin() < mesh.points.size();
}

/// Copies the group and connects it to its old rim. Does not move anything. `copies` tells
/// which new point belongs to which old one.
Modeled lift_faces(const PolyMesh& mesh, const FaceSet& faces, const std::vector<RimEdge>& rim,
                   std::map<Index, Index>& copies) {
    Modeled result{mesh, {}, {}, faces, {}};
    for (const Index f : faces) {
        for (Index& p : result.mesh.faces[f]) {
            const auto [copy, is_new] =
                copies.emplace(p, static_cast<Index>(result.mesh.points.size()));
            if (is_new) {
                result.mesh.points.push_back(mesh.points[p]);
                result.points.insert(copy->second);
            }
            p = copy->second;
        }
        const auto& face = result.mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            result.edges.insert(Edge(face[i], face[next_in(face, i)]));
        }
        result.direction = result.direction + face_area_normal(mesh, f);
    }
    result.direction = unit(result.direction);
    for (const RimEdge& edge : rim) {
        result.mesh.faces.push_back({edge.from, edge.to, copies.at(edge.to), copies.at(edge.from)});
    }
    return result;
}

} // namespace

Result<Modeled> extrude_faces(const PolyMesh& mesh, const FaceSet& faces) {
    if (faces.empty() || !known(mesh, faces)) {
        return nothing("Select one or more faces to extrude");
    }
    const auto rim = rim_of(mesh, faces);
    if (rim.empty()) {
        return nothing("All of a closed surface is selected. Select only a part to extrude");
    }
    std::map<Index, Index> copies;
    return finished(lift_faces(mesh, faces, rim, copies));
}

Result<Modeled> extrude_edges(const PolyMesh& mesh, const EdgeSet& edges) {
    const EdgeMap all(mesh);
    Modeled result{mesh, {}, {}, {}, {}};
    std::map<Index, Index> copies;
    const auto copy_of = [&](Index p) {
        const auto [copy, is_new] =
            copies.emplace(p, static_cast<Index>(result.mesh.points.size()));
        if (is_new) {
            result.mesh.points.push_back(mesh.points[p]);
            result.points.insert(copy->second);
        }
        return copy->second;
    };
    for (const Edge& edge : edges) {
        const EdgeMap::Entry* entry = all.find(edge);
        if (entry == nullptr || entry->faces.size() != 1) {
            continue;
        }
        const Index f = entry->faces[0];
        const auto& face = mesh.faces[f];
        const auto at = std::ranges::find(face, edge.a) - face.begin();
        const bool forwards = face[next_in(face, static_cast<std::size_t>(at))] == edge.b;
        const Index from = forwards ? edge.a : edge.b;
        const Index to = forwards ? edge.b : edge.a;
        const Index new_from = copy_of(from);
        const Index new_to = copy_of(to);
        result.mesh.faces.push_back({to, from, new_from, new_to});
        result.edges.insert(Edge(new_from, new_to));
        result.direction = result.direction - inwards(mesh, f, from, to);
    }
    if (result.edges.empty()) {
        return nothing("Only edges at an opening can be extruded. Select faces instead");
    }
    result.direction = unit(result.direction);
    return finished(std::move(result));
}

Result<Modeled> inset_faces(const PolyMesh& mesh, const FaceSet& faces, float width) {
    if (faces.empty() || !known(mesh, faces)) {
        return nothing("Select one or more faces to inset");
    }
    const auto rim = rim_of(mesh, faces);
    if (rim.empty()) {
        return nothing("All of a closed surface is selected. Select only a part to inset");
    }
    std::map<Index, Index> copies;
    Modeled result = lift_faces(mesh, faces, rim, copies);
    // Each point of the rim moves inwards from both of its edges.
    std::map<Index, std::vector<Vec3>> ways;
    for (const RimEdge& edge : rim) {
        const Vec3 way = inwards(mesh, edge.face, edge.from, edge.to);
        ways[edge.from].push_back(way);
        ways[edge.to].push_back(way);
    }
    for (const auto& [point, list] : ways) {
        Vec3 sum;
        for (const Vec3 way : list) {
            sum = sum + way;
        }
        // Along this sum, the distance to each edge grows by the cosine between them.
        const Vec3 way = unit(sum);
        const float cosine = std::max(dot(way, list.front()), 0.25F);
        const Index copy = copies.at(point);
        result.mesh.points[copy] = mesh.points[point] + way * (width / cosine);
    }
    return finished(std::move(result));
}

Result<Modeled> bevel_edges(const PolyMesh& mesh, const EdgeSet& wanted, float width) {
    const EdgeMap all(mesh);
    EdgeSet edges;
    PointSet touched;
    for (const Edge& edge : wanted) {
        const EdgeMap::Entry* entry = all.find(edge);
        if (entry != nullptr && entry->faces.size() == 2) {
            edges.insert(edge);
            touched.insert({edge.a, edge.b});
        }
    }
    if (edges.empty()) {
        return nothing("Select one or more edges between two faces to bevel");
    }
    // New edges may meet, but not cross.
    for (const EdgeMap::Entry& entry : all.all()) {
        if (touched.contains(entry.edge.a) || touched.contains(entry.edge.b)) {
            const float size = length(mesh.points[entry.edge.a] - mesh.points[entry.edge.b]);
            width = std::min(width, size * 0.49F);
        }
    }

    Modeled result{{mesh.points, {}}, {}, {}, {}, {}};
    const auto add_point = [&](Vec3 place) {
        result.mesh.points.push_back(place);
        return static_cast<Index>(result.mesh.points.size() - 1);
    };
    const auto is_beveled = [&](Index a, Index b) { return edges.contains(Edge(a, b)); };

    // Where beveled edges end at a point, that point slides along its other edges.
    struct Slide {
        Vec3 sum;
        int count = 0;
        Index point = none;
    };
    std::map<std::pair<Index, Index>, Slide> slides; // From a point, along the edge to another.
    const auto each_corner = [&](auto&& visit) {
        for (Index f = 0; f < mesh.faces.size(); ++f) {
            const auto& face = mesh.faces[f];
            for (std::size_t i = 0; i < face.size(); ++i) {
                visit(f, i, face[last_in(face, i)], face[i], face[next_in(face, i)]);
            }
        }
    };
    const auto sine = [&](Index p, Index a, Index b) {
        const Vec3 u = unit(mesh.points[a] - mesh.points[p]);
        const Vec3 v = unit(mesh.points[b] - mesh.points[p]);
        return std::max(length(cross(u, v)), 0.3F);
    };
    each_corner([&](Index, std::size_t, Index before, Index p, Index after) {
        const bool in = is_beveled(before, p);
        const bool out = is_beveled(p, after);
        if (in != out) {
            const Index along = in ? after : before;
            Slide& slide = slides[{p, along}];
            const Vec3 way = mesh.points[along] - mesh.points[p];
            const float step = std::min(width / sine(p, before, after), length(way) * 0.49F);
            slide.sum = slide.sum + mesh.points[p] + unit(way) * step;
            ++slide.count;
        }
    });
    for (auto& [key, slide] : slides) {
        slide.point = add_point(slide.sum * (1.0F / static_cast<float>(slide.count)));
    }

    // What replaces each corner of each face, in the order of the face.
    std::map<std::pair<Index, Index>, std::vector<Index>> corners; // By face and point.
    each_corner([&](Index f, std::size_t, Index before, Index p, Index after) {
        std::vector<Index> list;
        const bool in = is_beveled(before, p);
        const bool out = is_beveled(p, after);
        if (in && out) {
            const Vec3 place = mesh.points[p];
            // Into the face, as far away from one edge as from the other.
            const Vec3 side = inwards(mesh, f, p, after);
            const Vec3 way = unit(side + inwards(mesh, f, before, p));
            const float cosine = std::max(dot(way, side), 0.3F);
            list.push_back(add_point(place + way * (width / cosine)));
        } else if (in || out) {
            list.push_back(slides.at({p, in ? after : before}).point);
        } else {
            const auto first = slides.find({p, before});
            const auto second = slides.find({p, after});
            if (first != slides.end()) {
                list.push_back(first->second.point);
            }
            if (first == slides.end() || second == slides.end()) {
                list.push_back(p);
            }
            if (second != slides.end()) {
                list.push_back(second->second.point);
            }
        }
        corners[{f, p}] = std::move(list);
    });
    const auto add_face = [&](const std::vector<Index>& points) {
        std::vector<Index> face;
        for (const Index p : points) {
            if (std::ranges::find(face, p) == face.end()) {
                face.push_back(p);
            }
        }
        if (face.size() >= 3) {
            result.mesh.faces.push_back(std::move(face));
            return true;
        }
        return false;
    };
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        std::vector<Index> face;
        for (const Index p : mesh.faces[f]) {
            const auto& list = corners.at({f, p});
            face.insert(face.end(), list.begin(), list.end());
        }
        (void)add_face(face);
    }
    // In place of each edge.
    for (const Edge& edge : edges) {
        const auto* entry = all.find(edge);
        const auto goes_forwards = [&](Index f) {
            const auto& face = mesh.faces[f];
            const auto at =
                static_cast<std::size_t>(std::ranges::find(face, edge.a) - face.begin());
            return face[next_in(face, at)] == edge.b;
        };
        Index left = entry->faces[0];
        Index right = entry->faces[1];
        if (!goes_forwards(left)) {
            std::swap(left, right);
        }
        const auto new_face = static_cast<Index>(result.mesh.faces.size());
        if (add_face({corners.at({left, edge.b}).front(), corners.at({left, edge.a}).front(),
                      corners.at({right, edge.a}).front(), corners.at({right, edge.b}).front()})) {
            result.faces.insert(new_face);
        }
    }
    // In place of each point where several of the new faces meet.
    std::map<std::pair<Index, Index>, Index> leaving; // The face in which an edge starts.
    each_corner(
        [&](Index f, std::size_t, Index, Index p, Index after) { leaving[{p, after}] = f; });
    for (const Index p : touched) {
        std::vector<Index> around;
        std::size_t count = 0;
        Index first = none;
        for (const auto& [key, f] : leaving) {
            if (key.first == p) {
                ++count;
                // At a rim, begin with the face that has no other one on its right.
                if (first == none || !leaving.contains({key.second, p})) {
                    first = f;
                }
            }
        }
        Index f = first;
        for (std::size_t i = 0; i < count && f != none; ++i) {
            const auto& list = corners.at({f, p});
            around.insert(around.end(), list.rbegin(), list.rend());
            const auto& face = mesh.faces[f];
            const auto at = static_cast<std::size_t>(std::ranges::find(face, p) - face.begin());
            const auto next = leaving.find({p, face[last_in(face, at)]});
            f = next == leaving.end() ? none : next->second;
        }
        const auto new_face = static_cast<Index>(result.mesh.faces.size());
        if (add_face(around)) {
            result.faces.insert(new_face);
        }
    }
    for (const Index f : result.faces) {
        const auto& face = result.mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            result.points.insert(face[i]);
            result.edges.insert(Edge(face[i], face[next_in(face, i)]));
        }
    }
    return finished(std::move(result));
}

EdgeRing edge_ring(const PolyMesh& mesh, Edge start) {
    const EdgeMap all(mesh);
    EdgeRing ring;
    const EdgeMap::Entry* entry = all.find(start);
    if (entry == nullptr) {
        return ring;
    }
    using Side = std::pair<Index, Index>;
    std::set<Index> crossed;
    // Goes on from an edge through a face to the opposite edge.
    const auto cross_face = [&](Side edge, Index f) -> std::optional<Side> {
        const auto& face = mesh.faces[f];
        if (face.size() != 4 || !crossed.insert(f).second) {
            return std::nullopt;
        }
        const auto at =
            static_cast<std::size_t>(std::ranges::find(face, edge.first) - face.begin());
        const bool forwards = face[(at + 1) % 4] == edge.second;
        return forwards ? Side{face[(at + 3) % 4], face[(at + 2) % 4]}
                        : Side{face[(at + 1) % 4], face[(at + 2) % 4]};
    };
    std::deque<Side> sides{{start.a, start.b}};
    for (std::size_t direction = 0; direction < entry->faces.size() && direction < 2; ++direction) {
        Side side{start.a, start.b};
        Index face = entry->faces[direction];
        while (const auto next = cross_face(side, face)) {
            side = *next;
            if (Edge(side.first, side.second) == start) {
                ring.closed = true;
                break;
            }
            direction == 0 ? sides.push_back(side) : sides.push_front(side);
            const EdgeMap::Entry* beside = all.find(Edge(side.first, side.second));
            if (beside->faces.size() != 2) {
                break;
            }
            face = beside->faces[0] == face ? beside->faces[1] : beside->faces[0];
        }
        if (ring.closed) {
            break;
        }
    }
    ring.edges.assign(sides.begin(), sides.end());
    return ring;
}

Result<Modeled> loop_cut(const PolyMesh& mesh, Edge edge, int cuts, float place) {
    const EdgeRing ring = edge_ring(mesh, edge);
    if (ring.edges.size() < 2 || cuts < 1) {
        return nothing("A loop cut needs faces with four corners beside the edge");
    }
    Modeled result{mesh, {}, {}, {}, {}};
    /// The new points on an edge, in the direction of the ring's side.
    std::map<Edge, std::pair<Index, std::vector<Index>>> cut_points;
    for (const auto& [a, b] : ring.edges) {
        std::vector<Index> list;
        for (int cut = 1; cut <= cuts; ++cut) {
            const float t = cuts == 1 ? std::clamp(place, 0.0F, 1.0F)
                                      : static_cast<float>(cut) / static_cast<float>(cuts + 1);
            list.push_back(static_cast<Index>(result.mesh.points.size()));
            result.points.insert(list.back());
            result.mesh.points.push_back(mesh.points[a] * (1.0F - t) + mesh.points[b] * t);
        }
        cut_points[Edge(a, b)] = {a, std::move(list)};
    }
    // The whole edge from one point to the other, with what was cut into it.
    const auto along = [&](Index from, Index to) {
        std::vector<Index> line{from};
        if (const auto cut = cut_points.find(Edge(from, to)); cut != cut_points.end()) {
            const auto& [first, list] = cut->second;
            if (first == from) {
                line.insert(line.end(), list.begin(), list.end());
            } else {
                line.insert(line.end(), list.rbegin(), list.rend());
            }
        }
        line.push_back(to);
        return line;
    };
    // The faces that lie between two neighbours in the ring.
    std::set<std::pair<Edge, Edge>> between;
    for (std::size_t i = 0; i + 1 < ring.edges.size() + (ring.closed ? 1U : 0U); ++i) {
        const auto& p = ring.edges[i];
        const auto& q = ring.edges[(i + 1) % ring.edges.size()];
        const Edge first(p.first, p.second);
        const Edge second(q.first, q.second);
        between.insert({first, second});
        between.insert({second, first});
    }
    result.mesh.faces.clear();
    for (const auto& face : mesh.faces) {
        std::size_t start = face.size();
        for (std::size_t i = 0; i < face.size() && face.size() == 4; ++i) {
            if (between.contains({Edge(face[i], face[(i + 1) % 4]),
                                  Edge(face[(i + 3) % 4], face[(i + 2) % 4])})) {
                start = i;
                break;
            }
        }
        if (start < face.size()) {
            const auto near = along(face[start], face[(start + 1) % 4]);
            const auto far = along(face[(start + 3) % 4], face[(start + 2) % 4]);
            for (std::size_t i = 0; i + 1 < near.size(); ++i) {
                result.mesh.faces.push_back({near[i], near[i + 1], far[i + 1], far[i]});
                if (i > 0) {
                    result.edges.insert(Edge(near[i], far[i]));
                }
            }
            continue;
        }
        // At the end of an open ring, the next face only gets more corners.
        std::vector<Index> longer;
        for (std::size_t i = 0; i < face.size(); ++i) {
            const auto line = along(face[i], face[next_in(face, i)]);
            longer.insert(longer.end(), line.begin(), line.end() - 1);
        }
        result.mesh.faces.push_back(std::move(longer));
    }
    return finished(std::move(result));
}

Result<Modeled> subdivide_faces(const PolyMesh& mesh, const FaceSet& faces) {
    if (faces.empty() || !known(mesh, faces)) {
        return nothing("Select one or more faces to subdivide");
    }
    Modeled result{{mesh.points, {}}, {}, {}, {}, {}};
    std::map<Edge, Index> middles;
    for (const Index f : faces) {
        const auto& face = mesh.faces[f];
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Edge edge(face[i], face[next_in(face, i)]);
            if (middles.emplace(edge, static_cast<Index>(result.mesh.points.size())).second) {
                result.mesh.points.push_back((mesh.points[edge.a] + mesh.points[edge.b]) * 0.5F);
            }
        }
    }
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        if (!faces.contains(f)) {
            std::vector<Index> longer;
            for (std::size_t i = 0; i < face.size(); ++i) {
                longer.push_back(face[i]);
                const auto middle = middles.find(Edge(face[i], face[next_in(face, i)]));
                if (middle != middles.end()) {
                    longer.push_back(middle->second);
                }
            }
            result.mesh.faces.push_back(std::move(longer));
            continue;
        }
        const auto centre = static_cast<Index>(result.mesh.points.size());
        result.mesh.points.push_back(face_centre(mesh, f));
        for (std::size_t i = 0; i < face.size(); ++i) {
            const std::vector<Index> part{face[i],
                                          middles.at(Edge(face[i], face[next_in(face, i)])), centre,
                                          middles.at(Edge(face[last_in(face, i)], face[i]))};
            result.faces.insert(static_cast<Index>(result.mesh.faces.size()));
            result.points.insert(part.begin(), part.end());
            for (std::size_t k = 0; k < 4; ++k) {
                result.edges.insert(Edge(part[k], part[(k + 1) % 4]));
            }
            result.mesh.faces.push_back(part);
        }
    }
    return finished(std::move(result));
}

Result<Modeled> fill(const PolyMesh& mesh, const PointSet& points) {
    if (points.size() < 3 || !known_points(mesh, points)) {
        return nothing("Select the edges around a hole, or three or more points, to fill");
    }
    std::set<std::pair<Index, Index>> directed;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) {
            directed.emplace(face[i], face[next_in(face, i)]);
        }
    }
    // Around a hole, a new face goes against its neighbours.
    std::map<Index, Index> next;
    for (const auto& [from, to] : directed) {
        if (!directed.contains({to, from}) && points.contains(from) && points.contains(to)) {
            next[to] = from;
        }
    }
    std::vector<Index> face;
    for (Index p = *points.begin(); next.contains(p) && face.size() < points.size();) {
        face.push_back(p);
        p = next.at(p);
        if (p == face.front()) {
            break;
        }
    }
    if (face.size() != points.size()) {
        // Not one hole, so go around the middle of all points.
        face.assign(points.begin(), points.end());
        Vec3 centre;
        for (const Index p : face) {
            centre = centre + mesh.points[p];
        }
        centre = centre * (1.0F / static_cast<float>(face.size()));
        Vec3 normal;
        for (const Index p : face) {
            for (const Index q : face) {
                const Vec3 n = cross(mesh.points[p] - centre, mesh.points[q] - centre);
                normal = length(n) > length(normal) ? n : normal;
            }
        }
        if (length(normal) < 1e-12F) {
            return nothing("These points lie on a line, so there is no face between them");
        }
        normal = unit(normal);
        const Vec3 u = unit(mesh.points[face.front()] - centre);
        const Vec3 v = cross(normal, u);
        const auto angle = [&](Index p) {
            const Vec3 d = mesh.points[p] - centre;
            return std::atan2(dot(d, v), dot(d, u));
        };
        std::ranges::sort(face, {}, angle);
        int with = 0;
        int against = 0;
        for (std::size_t i = 0; i < face.size(); ++i) {
            with += directed.contains({face[i], face[next_in(face, i)]}) ? 1 : 0;
            against += directed.contains({face[next_in(face, i)], face[i]}) ? 1 : 0;
        }
        if (with > against) {
            std::ranges::reverse(face);
        }
    }
    for (const auto& other : mesh.faces) {
        if (other.size() == face.size() && std::ranges::is_permutation(other, face)) {
            return nothing("There is a face between these points already");
        }
    }
    Modeled result{mesh, points, {}, {static_cast<Index>(mesh.faces.size())}, {}};
    for (std::size_t i = 0; i < face.size(); ++i) {
        result.edges.insert(Edge(face[i], face[next_in(face, i)]));
    }
    result.mesh.faces.push_back(std::move(face));
    return finished(std::move(result));
}

Result<Modeled> delete_points(const PolyMesh& mesh, const PointSet& points) {
    if (points.empty()) {
        return nothing("Select what to delete");
    }
    Modeled result{{mesh.points, {}}, {}, {}, {}, {}};
    for (const auto& face : mesh.faces) {
        if (std::ranges::none_of(face, [&](Index p) { return points.contains(p); })) {
            result.mesh.faces.push_back(face);
        }
    }
    return finished(std::move(result));
}

Result<Modeled> delete_edges(const PolyMesh& mesh, const EdgeSet& edges) {
    FaceSet faces;
    const EdgeMap all(mesh);
    for (const Edge& edge : edges) {
        if (const auto* entry = all.find(edge)) {
            faces.insert(entry->faces.begin(), entry->faces.end());
        }
    }
    return delete_faces(mesh, faces);
}

Result<Modeled> delete_faces(const PolyMesh& mesh, const FaceSet& faces) {
    if (faces.empty()) {
        return nothing("Select what to delete");
    }
    Modeled result{{mesh.points, {}}, {}, {}, {}, {}};
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        if (!faces.contains(f)) {
            result.mesh.faces.push_back(mesh.faces[f]);
        }
    }
    return finished(std::move(result));
}

Result<Modeled> dissolve_edges(const PolyMesh& mesh, const EdgeSet& edges) {
    std::vector<std::vector<Index>> faces = mesh.faces;
    PointSet ends;
    bool changed = false;
    for (const Edge& edge : edges) {
        // The two faces that have it now, which may be the result of earlier edges.
        std::array<std::size_t, 2> beside{faces.size(), faces.size()};
        for (std::size_t f = 0; f < faces.size(); ++f) {
            for (std::size_t i = 0; i < faces[f].size(); ++i) {
                const Index next = faces[f][next_in(faces[f], i)];
                if (faces[f][i] == edge.a && next == edge.b) {
                    beside[0] = f;
                } else if (faces[f][i] == edge.b && next == edge.a) {
                    beside[1] = f;
                }
            }
        }
        if (beside[0] == faces.size() || beside[1] == faces.size() || beside[0] == beside[1]) {
            continue;
        }
        // From b around to a in one, and from a around to b in the other.
        std::vector<Index> joined;
        for (const auto& [f, from, to] :
             {std::tuple{beside[0], edge.b, edge.a}, std::tuple{beside[1], edge.a, edge.b}}) {
            const auto& face = faces[f];
            auto i = static_cast<std::size_t>(std::ranges::find(face, from) - face.begin());
            for (; face[i] != to; i = next_in(face, i)) {
                joined.push_back(face[i]);
            }
        }
        // If they shared more edges, the outline goes there and back again.
        for (std::size_t i = 0; i < joined.size() && joined.size() > 2;) {
            const std::size_t n = joined.size();
            if (joined[(i + n - 1) % n] == joined[(i + 1) % n]) {
                const Index spike = joined[i];
                std::erase(joined, spike);
                const auto twice = std::ranges::adjacent_find(joined);
                if (twice != joined.end()) {
                    joined.erase(twice);
                } else if (joined.size() > 1 && joined.front() == joined.back()) {
                    joined.pop_back();
                }
                i = 0;
            } else {
                ++i;
            }
        }
        if (joined.size() < 3 || PointSet(joined.begin(), joined.end()).size() != joined.size()) {
            continue;
        }
        faces[beside[0]] = std::move(joined);
        faces.erase(faces.begin() + static_cast<std::ptrdiff_t>(beside[1]));
        ends.insert({edge.a, edge.b});
        changed = true;
    }
    if (!changed) {
        return nothing("Select edges between two faces to dissolve");
    }
    // Points in the middle of what is now one line are not needed.
    for (const Index p : ends) {
        PointSet neighbours;
        bool needed = false;
        for (const auto& face : faces) {
            const auto at = std::ranges::find(face, p);
            if (at != face.end()) {
                const auto i = static_cast<std::size_t>(at - face.begin());
                neighbours.insert({face[last_in(face, i)], face[next_in(face, i)]});
                needed |= face.size() <= 3;
            }
        }
        if (neighbours.size() == 2 && !needed) {
            for (auto& face : faces) {
                std::erase(face, p);
            }
        }
    }
    return finished({{mesh.points, std::move(faces)}, {}, {}, {}, {}});
}

namespace {

/// Gives points other numbers, and removes the faces that collapse because of that.
Modeled rename_points(const PolyMesh& mesh, const std::vector<Index>& renamed) {
    Modeled result{{mesh.points, {}}, {}, {}, {}, {}};
    std::set<std::vector<Index>> seen;
    for (const auto& face : mesh.faces) {
        std::vector<Index> kept;
        for (const Index p : face) {
            if (std::ranges::find(kept, renamed[p]) == kept.end()) {
                kept.push_back(renamed[p]);
            }
        }
        std::vector<Index> sorted = kept;
        std::ranges::sort(sorted);
        if (kept.size() >= 3 && seen.insert(std::move(sorted)).second) {
            result.mesh.faces.push_back(std::move(kept));
        }
    }
    return result;
}

} // namespace

Result<Modeled> merge_points(const PolyMesh& mesh, const PointSet& points) {
    if (points.size() < 2 || !known_points(mesh, points)) {
        return nothing("Select two or more points to merge");
    }
    std::vector<Index> renamed(mesh.points.size());
    Vec3 centre;
    for (Index p = 0; p < renamed.size(); ++p) {
        renamed[p] = points.contains(p) ? *points.begin() : p;
    }
    for (const Index p : points) {
        centre = centre + mesh.points[p];
    }
    Modeled result = rename_points(mesh, renamed);
    result.mesh.points[*points.begin()] = centre * (1.0F / static_cast<float>(points.size()));
    result.points = {*points.begin()};
    return finished(std::move(result));
}

Result<Modeled> merge_close(const PolyMesh& mesh, float distance) {
    std::vector<Index> order(mesh.points.size());
    std::vector<Index> renamed(mesh.points.size());
    for (Index p = 0; p < order.size(); ++p) {
        order[p] = p;
        renamed[p] = p;
    }
    std::ranges::sort(order, {}, [&](Index p) { return mesh.points[p].x; });
    bool changed = false;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const Index p = order[i];
        if (renamed[p] != p) {
            continue;
        }
        for (std::size_t k = i + 1; k < order.size(); ++k) {
            const Index q = order[k];
            if (mesh.points[q].x - mesh.points[p].x > distance) {
                break;
            }
            if (renamed[q] == q && length(mesh.points[q] - mesh.points[p]) <= distance) {
                renamed[q] = p;
                changed = true;
            }
        }
    }
    if (!changed) {
        return nothing("No points are that close to each other");
    }
    return finished(rename_points(mesh, renamed));
}

Modeled flip_faces(const PolyMesh& mesh, const FaceSet& faces) {
    Modeled result{mesh, {}, {}, faces, {}};
    for (const Index f : faces) {
        std::ranges::reverse(result.mesh.faces[f]);
    }
    return result;
}

EdgeSet edge_loop(const PolyMesh& mesh, Edge start) {
    const EdgeMap all(mesh);
    EdgeSet loop;
    const EdgeMap::Entry* first = all.find(start);
    if (first == nullptr) {
        return loop;
    }
    std::map<Index, std::vector<const EdgeMap::Entry*>> at;
    for (const EdgeMap::Entry& entry : all.all()) {
        at[entry.edge.a].push_back(&entry);
        at[entry.edge.b].push_back(&entry);
    }
    loop.insert(start);
    const bool rim = first->faces.size() == 1;
    for (Index p : {start.a, start.b}) {
        const EdgeMap::Entry* edge = first;
        while (true) {
            const EdgeMap::Entry* next = nullptr;
            int choices = 0;
            for (const EdgeMap::Entry* other : at.at(p)) {
                if (other == edge) {
                    continue;
                }
                const bool fits =
                    rim ? other->faces.size() == 1
                        : at.at(p).size() == 4 && std::ranges::none_of(other->faces, [&](Index f) {
                              return std::ranges::find(edge->faces, f) != edge->faces.end();
                          });
                if (fits) {
                    next = other;
                    ++choices;
                }
            }
            if (choices != 1 || !loop.insert(next->edge).second) {
                break;
            }
            p = next->edge.a == p ? next->edge.b : next->edge.a;
            edge = next;
        }
    }
    return loop;
}

PointSet connected(const PolyMesh& mesh, const PointSet& points) {
    std::vector<std::vector<Index>> faces_at(mesh.points.size());
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        for (const Index p : mesh.faces[f]) {
            faces_at[p].push_back(f);
        }
    }
    PointSet found = points;
    std::vector<bool> seen(mesh.faces.size(), false);
    std::vector<Index> pending(points.begin(), points.end());
    while (!pending.empty()) {
        const Index p = pending.back();
        pending.pop_back();
        for (const Index f : faces_at[p]) {
            if (seen[f]) {
                continue;
            }
            seen[f] = true;
            for (const Index q : mesh.faces[f]) {
                if (found.insert(q).second) {
                    pending.push_back(q);
                }
            }
        }
    }
    return found;
}

PointSet points_of(const PolyMesh& mesh, const FaceSet& faces) {
    PointSet points;
    for (const Index f : faces) {
        points.insert(mesh.faces[f].begin(), mesh.faces[f].end());
    }
    return points;
}

PointSet points_of(const EdgeSet& edges) {
    PointSet points;
    for (const Edge& edge : edges) {
        points.insert({edge.a, edge.b});
    }
    return points;
}

FaceSet faces_between(const PolyMesh& mesh, const PointSet& points) {
    FaceSet faces;
    for (Index f = 0; f < mesh.faces.size(); ++f) {
        if (std::ranges::all_of(mesh.faces[f], [&](Index p) { return points.contains(p); })) {
            faces.insert(f);
        }
    }
    return faces;
}

EdgeSet edges_between(const PolyMesh& mesh, const PointSet& points) {
    EdgeSet edges;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Index next = face[next_in(face, i)];
            if (points.contains(face[i]) && points.contains(next)) {
                edges.insert(Edge(face[i], next));
            }
        }
    }
    return edges;
}

} // namespace nf::geometry
