// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/geometry/primitives.hpp"
#include "nexforge/geometry/ray.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <map>
#include <random>

using namespace nf;
using namespace nf::geometry;
using doctest::Approx;

namespace {

/// Every edge has exactly two faces, which go along it in opposite directions.
bool closed(const PolyMesh& mesh) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> uses;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) {
            ++uses[{face[i], face[(i + 1) % face.size()]}];
        }
    }
    for (const auto& [edge, count] : uses) {
        const auto back = uses.find({edge.second, edge.first});
        if (count != 1 || back == uses.end() || back->second != 1) {
            return false;
        }
    }
    return true;
}

/// 2 for everything like a ball, 0 for a ring.
int euler(const PolyMesh& mesh) {
    return static_cast<int>(mesh.points.size()) - static_cast<int>(EdgeMap(mesh).all().size()) +
           static_cast<int>(mesh.faces.size());
}

/// Positive if faces point outwards.
double volume(const PolyMesh& mesh) {
    double sum = 0.0;
    const MeshData data = to_mesh_data(mesh, false);
    for (std::size_t i = 0; i < data.indices.size(); i += 3) {
        const Vec3 a = data.vertices[data.indices[i]].position;
        const Vec3 b = data.vertices[data.indices[i + 1]].position;
        const Vec3 c = data.vertices[data.indices[i + 2]].position;
        sum += static_cast<double>(dot(a, cross(b, c))) / 6.0;
    }
    return sum;
}

double area(const PolyMesh& mesh) {
    double sum = 0.0;
    const MeshData data = to_mesh_data(mesh, false);
    for (std::size_t i = 0; i < data.indices.size(); i += 3) {
        const Vec3 a = data.vertices[data.indices[i]].position;
        sum += static_cast<double>(length(cross(data.vertices[data.indices[i + 1]].position - a,
                                                data.vertices[data.indices[i + 2]].position - a))) /
               2.0;
    }
    return sum;
}

/// The face that points this way the most.
std::uint32_t face_towards(const PolyMesh& mesh, Vec3 direction) {
    std::uint32_t best = 0;
    for (std::uint32_t f = 0; f < mesh.faces.size(); ++f) {
        best = dot(face_normal(mesh, f), direction) > dot(face_normal(mesh, best), direction)
                   ? f
                   : best;
    }
    return best;
}

void move(Modeled& made, float distance) {
    for (const auto p : made.points) {
        made.mesh.points[p] = made.mesh.points[p] + made.direction * distance;
    }
}

Edge edge_near(const PolyMesh& mesh, Vec3 place) {
    Edge best;
    float distance = 1e9F;
    const EdgeMap edges(mesh);
    for (const auto& entry : edges.all()) {
        const Vec3 middle = (mesh.points[entry.edge.a] + mesh.points[entry.edge.b]) * 0.5F;
        if (length(middle - place) < distance) {
            distance = length(middle - place);
            best = entry.edge;
        }
    }
    return best;
}

EdgeSet all_edges(const PolyMesh& mesh) {
    EdgeSet result;
    const EdgeMap edges(mesh);
    for (const auto& entry : edges.all()) {
        result.insert(entry.edge);
    }
    return result;
}

} // namespace

TEST_CASE("Shapes to start from are closed and point outwards") {
    constexpr double pi = 3.14159265;
    const auto check = [](const PolyMesh& mesh, int characteristic, double size) {
        CHECK(validate(mesh).ok());
        CHECK(closed(mesh));
        CHECK(euler(mesh) == characteristic);
        CHECK(volume(mesh) == Approx(size).epsilon(0.05));
        CHECK(validate(to_mesh_data(mesh, true)).ok());
    };
    check(poly_cube(), 2, 1.0);
    check(poly_sphere(), 2, pi / 6.0);
    check(poly_cylinder(), 2, pi / 4.0);
    check(poly_cone(), 2, pi / 12.0);
    check(poly_ring(), 0, 2.0 * pi * pi * 0.36 * 0.14 * 0.14);
    CHECK(validate(poly_plane()).ok());
    CHECK(face_normal(poly_plane(), 0).y == Approx(1.0F));
}

TEST_CASE("Damaged meshes are refused") {
    PolyMesh mesh = poly_cube();
    mesh.faces[2][1] = 99;
    CHECK_FALSE(validate(mesh).ok());
    mesh = poly_cube();
    mesh.faces[0] = {0, 1};
    CHECK_FALSE(validate(mesh).ok());
    mesh.faces[0] = {0, 1, 0};
    CHECK_FALSE(validate(mesh).ok());
    mesh = poly_cube();
    mesh.points[3].y = NAN;
    CHECK_FALSE(validate(mesh).ok());
    CHECK_FALSE(validate(PolyMesh{}).ok());
}

TEST_CASE("Faces with dents are cut into triangles that cover them exactly") {
    // An arrow head, a letter U and a star, all in a tilted plane.
    const auto tilted = [](std::vector<Vec2> outline) {
        PolyMesh mesh;
        mesh.faces.emplace_back();
        for (const Vec2 p : outline) {
            mesh.faces[0].push_back(static_cast<std::uint32_t>(mesh.points.size()));
            mesh.points.push_back(transform_point(rotation(Vec3{1, 2, 3}, 0.8F), {p.x, p.y, 0.5F}));
        }
        return mesh;
    };
    std::vector<Vec2> star;
    for (int i = 0; i < 10; ++i) {
        const float r = i % 2 == 0 ? 1.0F : 0.4F;
        const float a = static_cast<float>(i) * radians(36.0F);
        star.push_back({r * std::cos(a), r * std::sin(a)});
    }
    for (const auto& outline :
         {std::vector<Vec2>{{0, 0}, {2, 1}, {0, 2}, {0.5F, 1}},
          std::vector<Vec2>{{0, 0}, {3, 0}, {3, 3}, {2, 3}, {2, 1}, {1, 1}, {1, 3}, {0, 3}},
          star}) {
        const PolyMesh mesh = tilted(outline);
        const auto triangles = triangulate(mesh, 0);
        CHECK(triangles.size() == (outline.size() - 2) * 3);
        double exact = 0.0;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Vec2 a = outline[i];
            const Vec2 b = outline[(i + 1) % outline.size()];
            exact += static_cast<double>(a.x * b.y - b.x * a.y) / 2.0;
        }
        // Triangles outside of the outline would make the sum larger.
        CHECK(area(mesh) == Approx(exact).epsilon(0.001));
    }
}

TEST_CASE("Extruding a face makes the shape longer") {
    const PolyMesh cube = poly_cube();
    auto made = extrude_faces(cube, {face_towards(cube, {0, 1, 0})});
    REQUIRE(made.ok());
    CHECK(made.value().direction == Vec3{0, 1, 0});
    CHECK(made.value().points.size() == 4);
    move(made.value(), 2.0F);
    CHECK(closed(made.value().mesh));
    CHECK(made.value().mesh.points.size() == 12);
    CHECK(made.value().mesh.faces.size() == 10);
    CHECK(volume(made.value().mesh) == Approx(3.0));
    // Two faces beside each other go together: no wall between them.
    auto corner =
        extrude_faces(cube, {face_towards(cube, {0, 1, 0}), face_towards(cube, {1, 0, 0})});
    REQUIRE(corner.ok());
    CHECK(closed(corner.value().mesh));
    CHECK(corner.value().mesh.faces.size() == 6 + 6);
    CHECK(corner.value().direction.x == Approx(corner.value().direction.y));
    // All of it cannot be lifted.
    CHECK_FALSE(extrude_faces(cube, {0, 1, 2, 3, 4, 5}).ok());
    CHECK_FALSE(extrude_faces(cube, {}).ok());
    CHECK_FALSE(extrude_faces(cube, {77}).ok());
}

TEST_CASE("Extruding the rim of a plane makes it larger") {
    const PolyMesh plane = poly_plane();
    const Edge right = edge_near(plane, {0.5F, 0, 0});
    auto made = extrude_edges(plane, {right});
    REQUIRE(made.ok());
    CHECK(made.value().direction.x == Approx(1.0F));
    move(made.value(), 1.0F);
    CHECK(area(made.value().mesh) == Approx(2.0));
    CHECK(face_normal(made.value().mesh, 1).y == Approx(1.0F));
    CHECK_FALSE(extrude_edges(poly_cube(), {Edge(0, 1)}).ok());
}

TEST_CASE("Inset makes an even border") {
    const PolyMesh cube = poly_cube();
    const auto top = face_towards(cube, {0, 1, 0});
    const auto made = inset_faces(cube, {top}, 0.2F);
    REQUIRE(made.ok());
    const PolyMesh& mesh = made.value().mesh;
    CHECK(closed(mesh));
    CHECK(volume(mesh) == Approx(1.0));
    REQUIRE(made.value().faces.size() == 1);
    const PolyMesh inner{mesh.points, {mesh.faces[*made.value().faces.begin()]}};
    CHECK(area(inner) == Approx(0.36)); // 0.6 x 0.6
    // Two faces of a plane keep the line between them.
    const auto halves = loop_cut(poly_plane(), edge_near(poly_plane(), {0.5F, 0, 0}), 1, 0.5F);
    REQUIRE(halves.ok());
    const auto both = inset_faces(halves.value().mesh, {0, 1}, 0.1F);
    REQUIRE(both.ok());
    double inside = 0.0;
    for (const auto f : both.value().faces) {
        inside += area({both.value().mesh.points, {both.value().mesh.faces[f]}});
    }
    CHECK(inside == Approx(0.64));
    CHECK(area(both.value().mesh) == Approx(1.0));
}

TEST_CASE("A bevel cuts edges off evenly and leaves no holes") {
    const PolyMesh cube = poly_cube();
    // One edge: a prism with two short sides of 0.1 is gone.
    const auto one = bevel_edges(cube, {edge_near(cube, {0.5F, 0.5F, 0})}, 0.1F);
    REQUIRE(one.ok());
    CHECK(closed(one.value().mesh));
    CHECK(euler(one.value().mesh) == 2);
    CHECK(volume(one.value().mesh) == Approx(1.0 - 0.005));
    CHECK(one.value().mesh.faces.size() == 7);
    CHECK(one.value().faces.size() == 1);
    // All of them: 6 faces, 12 edges and 8 corners.
    const auto all = bevel_edges(cube, all_edges(cube), 0.1F);
    REQUIRE(all.ok());
    CHECK(closed(all.value().mesh));
    CHECK(euler(all.value().mesh) == 2);
    CHECK(all.value().mesh.faces.size() == 26);
    CHECK(volume(all.value().mesh) < 1.0);
    CHECK(volume(all.value().mesh) > 0.9);
    // Every other way to choose edges of a cube.
    const EdgeSet edges = all_edges(cube);
    const std::vector<Edge> list(edges.begin(), edges.end());
    for (unsigned chosen = 1; chosen < 4096; ++chosen) {
        EdgeSet some;
        for (unsigned i = 0; i < 12; ++i) {
            if ((chosen >> i & 1U) != 0) {
                some.insert(list[i]);
            }
        }
        const auto made = bevel_edges(cube, some, 0.1F);
        REQUIRE(made.ok());
        REQUIRE(validate(made.value().mesh).ok());
        REQUIRE(closed(made.value().mesh));
        REQUIRE(euler(made.value().mesh) == 2);
        REQUIRE(volume(made.value().mesh) < 1.0);
        REQUIRE(volume(made.value().mesh) > 0.85);
    }
    // Too wide a bevel stops where it would meet itself.
    const auto wide = bevel_edges(cube, {list[0]}, 50.0F);
    REQUIRE(wide.ok());
    CHECK(closed(wide.value().mesh));
    CHECK(volume(wide.value().mesh) > 0.8);
    CHECK_FALSE(bevel_edges(poly_plane(), {Edge(0, 1)}, 0.1F).ok());
}

TEST_CASE("Loop cuts go around") {
    const PolyMesh cube = poly_cube();
    const auto made = loop_cut(cube, edge_near(cube, {0.5F, 0, 0.5F}), 1, 0.5F);
    REQUIRE(made.ok());
    CHECK(closed(made.value().mesh));
    CHECK(made.value().mesh.faces.size() == 10);
    CHECK(made.value().points.size() == 4);
    CHECK(made.value().edges.size() == 4);
    for (const auto p : made.value().points) {
        CHECK(made.value().mesh.points[p].y == Approx(0.0F));
    }
    const auto more = loop_cut(cube, edge_near(cube, {0.5F, 0, 0.5F}), 3, 0.1F);
    REQUIRE(more.ok());
    CHECK(more.value().mesh.faces.size() == 6 + 4 * 3);
    CHECK(closed(more.value().mesh));
    // All points of a cut are at the same side.
    const auto high = loop_cut(cube, edge_near(cube, {0.5F, 0, 0.5F}), 1, 0.9F);
    float height = high.value().mesh.points[*high.value().points.begin()].y;
    for (const auto p : high.value().points) {
        CHECK(high.value().mesh.points[p].y == Approx(height));
    }
    // Stops at faces with other numbers of corners, without leaving a hole.
    const PolyMesh ball = poly_sphere(8, 5);
    const auto across = loop_cut(ball, edge_near(ball, {0, 0.15F, 0.48F}), 1, 0.5F);
    REQUIRE(across.ok());
    CHECK(closed(across.value().mesh));
    CHECK(euler(across.value().mesh) == 2);
    const PolyMesh cone = poly_cone(5);
    CHECK_FALSE(loop_cut(cone, Edge(0, 5), 1, 0.5F).ok());
}

TEST_CASE("Subdividing keeps the form, and neighbours stay connected") {
    const PolyMesh cube = poly_cube();
    const auto made = subdivide_faces(cube, {0, 3});
    REQUIRE(made.ok());
    CHECK(closed(made.value().mesh));
    CHECK(made.value().mesh.faces.size() == 4 + 8);
    CHECK(made.value().faces.size() == 8);
    CHECK(volume(made.value().mesh) == Approx(1.0));
}

TEST_CASE("Deleting makes a hole, and filling closes it") {
    const PolyMesh cube = poly_cube();
    const auto open = delete_faces(cube, {2});
    REQUIRE(open.ok());
    CHECK_FALSE(closed(open.value().mesh));
    CHECK(open.value().mesh.points.size() == 8);
    const auto again =
        fill(open.value().mesh, PointSet(cube.faces[2].begin(), cube.faces[2].end()));
    REQUIRE(again.ok());
    CHECK(closed(again.value().mesh));
    CHECK(volume(again.value().mesh) == Approx(1.0));
    // There is one already.
    CHECK_FALSE(fill(cube, PointSet(cube.faces[2].begin(), cube.faces[2].end())).ok());
    CHECK_FALSE(fill(cube, {0, 1}).ok());
    // A corner takes its three faces along, and its point.
    const auto corner = delete_points(cube, {7});
    REQUIRE(corner.ok());
    CHECK(corner.value().mesh.faces.size() == 3);
    CHECK(corner.value().mesh.points.size() == 7);
    CHECK(validate(corner.value().mesh).ok());
    CHECK(delete_edges(cube, {Edge(0, 1)}).value().mesh.faces.size() == 4);
    CHECK_FALSE(delete_faces(cube, {0, 1, 2, 3, 4, 5}).ok());
}

TEST_CASE("Dissolving undoes a loop cut") {
    const PolyMesh cube = poly_cube();
    const auto cut = loop_cut(cube, edge_near(cube, {0.5F, 0, 0.5F}), 1, 0.3F);
    const auto back = dissolve_edges(cut.value().mesh, cut.value().edges);
    REQUIRE(back.ok());
    CHECK(back.value().mesh.faces.size() == 6);
    CHECK(back.value().mesh.points.size() == 8);
    CHECK(closed(back.value().mesh));
    CHECK(volume(back.value().mesh) == Approx(1.0));
    // Two sides of a cube become one bent face.
    const auto bent = dissolve_edges(cube, {Edge(0, 1)});
    REQUIRE(bent.ok());
    CHECK(bent.value().mesh.faces.size() == 5);
    CHECK(closed(bent.value().mesh));
}

TEST_CASE("Merging points closes the gap") {
    const PolyMesh cube = poly_cube();
    const auto top = cube.faces[face_towards(cube, {0, 1, 0})];
    const auto roof = merge_points(cube, PointSet(top.begin(), top.end()));
    REQUIRE(roof.ok());
    CHECK(closed(roof.value().mesh));
    CHECK(roof.value().mesh.points.size() == 5);
    CHECK(volume(roof.value().mesh) == Approx(1.0 / 3.0)); // A pyramid.
    // Two halves that only touch.
    PolyMesh parts = poly_plane();
    for (const Vec3 p : poly_plane().points) {
        parts.points.push_back(p + Vec3{1.0F, 0.00001F, 0.0F});
    }
    parts.faces.push_back({4, 5, 6, 7});
    const auto joined = merge_close(parts, 0.001F);
    REQUIRE(joined.ok());
    CHECK(joined.value().mesh.points.size() == 6);
    CHECK_FALSE(merge_close(joined.value().mesh, 0.001F).ok());
}

TEST_CASE("Loops, connected parts and turned faces") {
    const PolyMesh ball = poly_sphere(8, 6);
    const auto equator = edge_loop(ball, edge_near(ball, {0.19F, 0, 0.46F}));
    CHECK(equator.size() == 8);
    const auto up = edge_loop(ball, edge_near(ball, {0, 0.12F, 0.48F}));
    CHECK(up.size() == 6); // From pole to pole, where eight edges meet.
    const PolyMesh plane = poly_plane();
    CHECK(edge_loop(plane, Edge(0, 1)).size() == 4);

    PolyMesh two = poly_cube();
    for (const Vec3 p : poly_cube().points) {
        two.points.push_back(p + Vec3{5, 0, 0});
    }
    two.faces.push_back({8, 9, 10});
    CHECK(connected(two, {0}).size() == 8);
    CHECK(connected(two, {8}) == PointSet{8, 9, 10});

    const auto inside_out = flip_faces(poly_cube(), {0, 1, 2, 3, 4, 5});
    CHECK(volume(inside_out.mesh) == Approx(-1.0));
    CHECK(faces_between(poly_cube(), {4, 5, 6, 7}).size() == 1);
    CHECK(edges_between(poly_cube(), {4, 5, 6, 7}).size() == 4);
}

TEST_CASE("Rounding turns a cube into a ball and keeps rims") {
    const PolyMesh cube = poly_cube();
    for (const int levels : {1, 2, 3}) {
        const PolyMesh round = rounded(cube, levels);
        CHECK(closed(round));
        CHECK(euler(round) == 2);
        CHECK(round.faces.size() == rounded_face_count(cube, levels));
        CHECK(round.faces.size() == std::size_t{6} << (2 * levels));
    }
    const PolyMesh ball = rounded(cube, 4);
    float least = 1.0F;
    float most = 0.0F;
    for (const Vec3 p : ball.points) {
        least = std::min(least, length(p));
        most = std::max(most, length(p));
    }
    CHECK(least > 0.40F * 0.9F);
    CHECK(most < 0.5F);
    CHECK(most / least < 1.2F);
    // A flat piece stays flat, and only its corners get rounder.
    const PolyMesh flat = rounded(poly_plane(), 3);
    for (const Vec3 p : flat.points) {
        CHECK(p.y == Approx(0.0F));
    }
    CHECK(area(flat) < 1.0);
    CHECK(area(flat) > 0.65);
}

TEST_CASE("Smooth meshes have round normals, but keep sharp edges") {
    const MeshData ball = to_mesh_data(poly_sphere(), true);
    for (const Vertex& vertex : ball.vertices) {
        CHECK(dot(vertex.normal, normalise(vertex.position)) > 0.98F);
    }
    const MeshData can = to_mesh_data(poly_cylinder(), true);
    for (const Vertex& vertex : can.vertices) {
        // Either the round side or a flat end, but nothing in between.
        const float up = std::abs(vertex.normal.y);
        CHECK((up < 1e-3F || up > 0.999F));
    }
}

TEST_CASE("Long random sessions never break a mesh") {
    std::mt19937 random(7);
    const auto pick = [&](std::size_t count) {
        return static_cast<std::uint32_t>(random() % std::max<std::size_t>(count, 1));
    };
    int done = 0;
    for (int session = 0; session < 40; ++session) {
        PolyMesh mesh = session % 3 == 0   ? poly_cube()
                        : session % 3 == 1 ? poly_cylinder(6)
                                           : poly_ring(5, 4);
        const int form = euler(mesh);
        for (int step = 0; step < 12 && mesh.faces.size() < 1500; ++step) {
            FaceSet faces;
            for (std::uint32_t i = 0; i < 1 + pick(3); ++i) {
                faces.insert(pick(mesh.faces.size()));
            }
            const auto& face = mesh.faces[*faces.begin()];
            const Edge edge(face[0], face[1]);
            const unsigned tool = pick(7);
            CAPTURE(session);
            CAPTURE(step);
            CAPTURE(tool);
            auto made = tool == 0   ? extrude_faces(mesh, faces)
                        : tool == 1 ? inset_faces(mesh, faces, 0.02F)
                        : tool == 2 ? bevel_edges(mesh, {edge}, 0.02F)
                        : tool == 3 ? loop_cut(mesh, edge, 1 + static_cast<int>(pick(2)), 0.4F)
                        : tool == 4 ? subdivide_faces(mesh, faces)
                        : tool == 5
                            ? dissolve_edges(mesh, {edge})
                            : bevel_edges(mesh, edges_between(mesh, points_of(mesh, faces)), 0.01F);
            if (!made) {
                continue;
            }
            move(made.value(), tool == 0 ? 0.1F : 0.0F);
            REQUIRE(validate(made.value().mesh).ok());
            const bool touching = [&] {
                // Faces that only share a point can be lifted apart, which changes the form.
                return tool <= 1 && faces.size() > 1;
            }();
            REQUIRE((closed(made.value().mesh) || touching));
            if (!closed(made.value().mesh)) {
                break;
            }
            CHECK((euler(made.value().mesh) == form || touching));
            if (euler(made.value().mesh) != form) {
                break;
            }
            for (const auto p : made.value().points) {
                REQUIRE(p < made.value().mesh.points.size());
            }
            for (const auto f : made.value().faces) {
                REQUIRE(f < made.value().mesh.faces.size());
            }
            mesh = std::move(made.value().mesh);
            ++done;
        }
    }
    CHECK(done > 200);
}
