// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/primitives.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <limits>
#include <map>
#include <tuple>

using namespace nf;
using namespace nf::geometry;

namespace {

struct Triangle {
    Vec3 a, b, c;
    [[nodiscard]] Vec3 scaled_normal() const { return cross(b - a, c - a); }
};

std::vector<Triangle> triangles_of(const MeshData& mesh) {
    std::vector<Triangle> triangles;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        triangles.push_back({mesh.vertices[mesh.indices[i]].position,
                             mesh.vertices[mesh.indices[i + 1]].position,
                             mesh.vertices[mesh.indices[i + 2]].position});
    }
    return triangles;
}

float area(const MeshData& mesh) {
    float total = 0.0F;
    for (const Triangle& t : triangles_of(mesh)) {
        total += length(t.scaled_normal()) * 0.5F;
    }
    return total;
}

/// Positive when the triangles of a closed mesh face outwards.
float volume(const MeshData& mesh) {
    float total = 0.0F;
    for (const Triangle& t : triangles_of(mesh)) {
        total += dot(t.a, cross(t.b, t.c)) / 6.0F;
    }
    return total;
}

/// In a closed mesh each edge is used once in each direction.
bool is_closed(const MeshData& mesh) {
    using Point = std::tuple<float, float, float>;
    const auto key = [](Vec3 v) { return Point{v.x, v.y, v.z}; };
    std::map<std::pair<Point, Point>, int> edges;
    for (const Triangle& t : triangles_of(mesh)) {
        for (const auto& [from, to] : {std::pair{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
            ++edges[{key(from), key(to)}];
        }
    }
    for (const auto& [edge, count] : edges) {
        const auto opposite = edges.find({edge.second, edge.first});
        if (count != 1 || opposite == edges.end() || opposite->second != 1) {
            return false;
        }
    }
    return true;
}

void check_basics(const MeshData& mesh) {
    CHECK(validate(mesh).ok());
    for (const Vertex& vertex : mesh.vertices) {
        CHECK(length(vertex.normal) == doctest::Approx(1.0));
    }
    // Vertex normals and triangle sides must agree, and no triangle is degenerate.
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const Triangle t = triangles_of(mesh)[i / 3];
        CHECK(length(t.scaled_normal()) > 0.0F);
        for (std::size_t corner = 0; corner < 3; ++corner) {
            CHECK(dot(t.scaled_normal(), mesh.vertices[mesh.indices[i + corner]].normal) > 0.0F);
        }
    }
}

} // namespace

TEST_CASE("The cube is closed, faces outwards and has the right size") {
    const MeshData cube = make_cube(2.0F);
    check_basics(cube);
    CHECK(cube.vertices.size() == 24);
    CHECK(cube.indices.size() == 36);
    CHECK(is_closed(cube));
    CHECK(volume(cube) == doctest::Approx(8.0));
    CHECK(area(cube) == doctest::Approx(24.0));
}

TEST_CASE("The plane faces up and has the right size") {
    const MeshData plane = make_plane(2.0F, 3.0F);
    check_basics(plane);
    CHECK(area(plane) == doctest::Approx(6.0));
    for (const Vertex& vertex : plane.vertices) {
        CHECK(vertex.normal == Vec3{0.0F, 1.0F, 0.0F});
        CHECK(vertex.position.y == 0.0F);
        CHECK(std::abs(vertex.position.x) == 1.0F);
        CHECK(std::abs(vertex.position.z) == 1.5F);
    }
}

TEST_CASE("The sphere is closed, faces outwards and has the right size") {
    for (const auto& [segments, rings] : {std::pair{3U, 2U}, {16U, 8U}, {5U, 9U}}) {
        const MeshData sphere = make_sphere(2.0F, segments, rings);
        check_basics(sphere);
        CHECK(is_closed(sphere));
        CHECK(sphere.vertices.size() == (segments + 1) * (rings + 1));
        CHECK(volume(sphere) > 0.0F);
        for (const Vertex& vertex : sphere.vertices) {
            CHECK(length(vertex.position) == doctest::Approx(2.0));
        }
    }
    const MeshData fine = make_sphere(1.0F, 64, 32);
    for (const Triangle& t : triangles_of(fine)) {
        // No triangle goes back over the whole texture where its ends meet.
        CHECK(length(t.a - t.b) < 0.2F);
    }
    for (std::size_t i = 0; i < fine.indices.size(); i += 3) {
        const auto u = [&](std::size_t k) { return fine.vertices[fine.indices[i + k]].uv.x; };
        CHECK(std::max({u(0), u(1), u(2)}) - std::min({u(0), u(1), u(2)}) < 0.05F);
    }
    // 4/3 pi r^3 = 33.51. A fine mesh lies just inside the true sphere.
    CHECK(volume(make_sphere(2.0F, 128, 64)) == doctest::Approx(33.51).epsilon(0.005));
}

TEST_CASE("Too few segments or rings are raised to the minimum") {
    CHECK(is_closed(make_sphere(1.0F, 0, 0)));
}

TEST_CASE("Broken meshes are rejected") {
    const MeshData good = make_plane();
    MeshData mesh;
    CHECK_FALSE(validate(mesh).ok());

    mesh = good;
    mesh.indices.pop_back();
    CHECK_FALSE(validate(mesh).ok());

    mesh = good;
    mesh.indices[0] = 4;
    CHECK_FALSE(validate(mesh).ok());

    mesh = good;
    mesh.vertices[1].position.y = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(validate(mesh).ok());
}
