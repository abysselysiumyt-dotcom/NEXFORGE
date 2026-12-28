// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_picker.hpp"

#include "nexforge/geometry/primitives.hpp"

namespace nf {
namespace {

std::size_t index_of(scene::Shape shape) { return static_cast<std::size_t>(shape); }

} // namespace

geometry::MeshData make_shape(scene::Shape shape) {
    switch (shape) {
    case scene::Shape::Cube:
        return geometry::make_cube();
    case scene::Shape::Sphere:
        return geometry::make_sphere();
    case scene::Shape::Plane:
        return geometry::make_plane();
    }
    return {};
}

ScenePicker::ScenePicker()
    : meshes_{make_shape(scene::Shape::Cube), make_shape(scene::Shape::Sphere),
              make_shape(scene::Shape::Plane)},
      silhouettes_{geometry::SilhouetteFinder(meshes_[0]), geometry::SilhouetteFinder(meshes_[1]),
                   geometry::SilhouetteFinder(meshes_[2])} {}

std::optional<ScenePicker::Hit> ScenePicker::pick(const scene::Scene& scene,
                                                  const geometry::Ray& ray) const {
    std::optional<Hit> nearest;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto& shape = scene.shape(entity);
        if (!shape) {
            return;
        }
        const auto distance = geometry::intersect(ray, meshes_[index_of(shape->shape)], world);
        if (distance && (!nearest || *distance < nearest->distance)) {
            nearest = Hit{entity, *distance};
        }
    });
    return nearest;
}

std::vector<std::pair<Vec3, Vec3>> ScenePicker::outline(const scene::Scene& scene,
                                                        scene::Entity entity, Vec3 eye) const {
    const auto& shape = scene.shape(entity);
    if (!shape) {
        return {};
    }
    return silhouettes_[index_of(shape->shape)].find(scene.world_matrix(entity), eye);
}

} // namespace nf
