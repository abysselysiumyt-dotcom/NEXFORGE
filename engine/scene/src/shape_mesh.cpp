// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/shape_mesh.hpp"

#include "nexforge/geometry/primitives.hpp"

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
