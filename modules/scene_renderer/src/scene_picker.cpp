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

ScenePicker::ScenePicker(ModelCache* models)
    : models_(models), meshes_{make_shape(scene::Shape::Cube), make_shape(scene::Shape::Sphere),
                               make_shape(scene::Shape::Plane)},
      silhouettes_{geometry::SilhouetteFinder(meshes_[0]), geometry::SilhouetteFinder(meshes_[1]),
                   geometry::SilhouetteFinder(meshes_[2])} {}

std::optional<ScenePicker::Hit> ScenePicker::pick(const scene::Scene& scene,
                                                  const geometry::Ray& ray) const {
    std::optional<Hit> nearest;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto look = [&](const geometry::MeshData& mesh, const Mat4& place, bool both_sides) {
            const auto distance = geometry::intersect(ray, mesh, place, both_sides);
            if (distance && (!nearest || *distance < nearest->distance)) {
                nearest = Hit{entity, *distance};
            }
        };
        if (const auto& shape = scene.shape(entity)) {
            look(meshes_[index_of(shape->shape)], world, false);
        }
        if (const model::Model* model = find_model(scene, entity)) {
            for (const model::Part& part : model->parts) {
                look(model->meshes[part.mesh], world * part.transform,
                     model->materials[part.material].double_sided);
            }
        }
    });
    return nearest;
}

const model::Model* ScenePicker::find_model(const scene::Scene& scene, scene::Entity entity) const {
    const auto& component = scene.components(entity).model;
    const ModelCache::Model* model =
        component && models_ != nullptr ? models_->get(component->model) : nullptr;
    return model != nullptr ? &model->data : nullptr;
}

std::vector<std::pair<Vec3, Vec3>> ScenePicker::outline(const scene::Scene& scene,
                                                        scene::Entity entity, Vec3 eye) const {
    std::vector<std::pair<Vec3, Vec3>> lines;
    const Mat4 world = scene.world_matrix(entity);
    if (const auto& shape = scene.shape(entity)) {
        lines = silhouettes_[index_of(shape->shape)].find(world, eye);
    }
    if (const model::Model* model = find_model(scene, entity)) {
        // The silhouette of a detailed model would be thousands of lines.
        const auto corner = [&](unsigned bits) {
            const model::Bounds& b = model->bounds;
            return transform_point(world, {(bits & 1U) != 0 ? b.max.x : b.min.x,
                                           (bits & 2U) != 0 ? b.max.y : b.min.y,
                                           (bits & 4U) != 0 ? b.max.z : b.min.z});
        };
        for (unsigned from = 0; from < 8; ++from) {
            for (const unsigned axis : {1U, 2U, 4U}) {
                if ((from & axis) == 0) {
                    lines.emplace_back(corner(from), corner(from | axis));
                }
            }
        }
    }
    return lines;
}

Vec3 ScenePicker::centre(const scene::Scene& scene, scene::Entity entity) const {
    const model::Model* model = find_model(scene, entity);
    const Vec3 local = model != nullptr ? (model->bounds.min + model->bounds.max) * 0.5F : Vec3{};
    return transform_point(scene.world_matrix(entity), local);
}

} // namespace nf
