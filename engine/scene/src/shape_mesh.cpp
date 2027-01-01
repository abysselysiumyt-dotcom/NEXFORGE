// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/shape_mesh.hpp"

#include "nexforge/geometry/primitives.hpp"

#include <cmath>
#include <numbers>

namespace nf::scene {

geometry::MeshData mesh_of(const ShapeComponent& shape) {
    switch (shape.shape) {
    case Shape::Cube:
        return geometry::make_cube();
    case Shape::Sphere:
        return geometry::make_sphere();
    case Shape::Plane:
        return geometry::make_plane();
    case Shape::Custom:
        break;
    }
    if (!shape.mesh) {
        return {};
    }
    // Rounding makes many small faces, and only looks round if their edges do not show.
    return shape.rounding > 0
               ? geometry::to_mesh_data(geometry::rounded(*shape.mesh, shape.rounding), true)
               : geometry::to_mesh_data(*shape.mesh, shape.smooth);
}

float volume_of(const ShapeComponent& shape, const Mat4& world) {
    const float scale = std::abs(determinant3(world));
    switch (shape.shape) {
    case Shape::Cube:
        return scale;
    case Shape::Sphere:
        return scale * std::numbers::pi_v<float> / 6.0F;
    case Shape::Plane:
        return 0.0F;
    case Shape::Custom:
        break;
    }
    // Each triangle and the origin make a pyramid. Those on the far side count negative.
    const geometry::MeshData mesh = mesh_of(shape);
    float sum = 0.0F;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const Vec3 a = mesh.vertices[mesh.indices[i]].position;
        const Vec3 b = mesh.vertices[mesh.indices[i + 1]].position;
        const Vec3 c = mesh.vertices[mesh.indices[i + 2]].position;
        sum += dot(a, cross(b, c)) / 6.0F;
    }
    return std::abs(sum) * scale;
}

MeshRef modeled(const ShapeComponent& shape) {
    static const MeshRef cube(geometry::poly_cube());
    static const MeshRef sphere(geometry::poly_sphere());
    static const MeshRef plane(geometry::poly_plane());
    switch (shape.shape) {
    case Shape::Cube:
        return cube;
    case Shape::Sphere:
        return sphere;
    case Shape::Plane:
        return plane;
    case Shape::Custom:
        break;
    }
    return shape.mesh;
}

} // namespace nf::scene
