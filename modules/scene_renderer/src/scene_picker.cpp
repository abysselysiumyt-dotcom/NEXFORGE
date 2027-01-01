// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_picker.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/skin.hpp"
#include "nexforge/scene/water.hpp"
#include "nexforge/scene_renderer/skinned_model.hpp"

#include <algorithm>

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
    case scene::Shape::Custom:
        break;
    }
    return {};
}

ScenePicker::ScenePicker(ModelCache* models)
    : models_(models), meshes_{make_shape(scene::Shape::Cube), make_shape(scene::Shape::Sphere),
                               make_shape(scene::Shape::Plane)},
      silhouettes_{geometry::SilhouetteFinder(meshes_[0]), geometry::SilhouetteFinder(meshes_[1]),
                   geometry::SilhouetteFinder(meshes_[2])} {}

std::optional<ScenePicker::Hit>
ScenePicker::pick(const scene::Scene& scene, const geometry::Ray& ray, scene::Entity only) const {
    std::optional<Hit> nearest;
    std::optional<Hit> water;
    float clarity = 0.0F;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        if (only != scene::Entity{} && entity != only) {
            return;
        }
        if (const auto& component = scene.components(entity).water) {
            const scene::WaterArea area = scene::water_area(*component, world);
            const auto distance =
                geometry::intersect_plane(ray, area.centre, Vec3{0.0F, 1.0F, 0.0F});
            if (distance && area.covers(ray.at(*distance)) &&
                (!water || *distance < water->distance)) {
                water = Hit{entity, *distance};
                clarity = component->clarity;
            }
        }
        const auto look = [&](const geometry::MeshData& mesh, const Mat4& place, bool both_sides) {
            const auto distance = geometry::intersect(ray, mesh, place, both_sides);
            if (distance && (!nearest || *distance < nearest->distance)) {
                nearest = Hit{entity, *distance};
            }
        };
        if (const Bent* bent = find_bent(scene, entity)) {
            look(bent->mesh, world, bent->both_sides);
            return;
        }
        if (const auto& shape = scene.shape(entity)) {
            const Modeled* modeled = find_modeled(*shape);
            if (modeled != nullptr) {
                look(modeled->mesh, world, false);
            } else if (shape->shape != scene::Shape::Custom) {
                look(meshes_[index_of(shape->shape)], world, false);
            }
        }
        if (const model::Model* model = find_model(scene, entity)) {
            for (const model::Part& part : model->parts) {
                look(model->meshes[part.mesh], world * part.transform,
                     model->materials[part.material].double_sided);
            }
        }
    });
    // One sees through water, so what is not too deep in it counts instead.
    return water && (!nearest || nearest->distance > water->distance + clarity) ? water : nearest;
}

const ScenePicker::Bent* ScenePicker::find_bent(const scene::Scene& scene,
                                                scene::Entity entity) const {
    const auto& skin = scene.components(entity).skin;
    if (!skin) {
        return nullptr;
    }
    std::vector<Mat4> pose = scene::pose_of(scene, entity);
    const auto& shape = scene.shape(entity);
    const model::Model* model = shape ? nullptr : find_model(scene, entity);
    if (pose.empty() || (shape ? shape->shape != scene::Shape::Custom || !shape->mesh ||
                                     shape->mesh->points.size() != skin->weights->size()
                               : model == nullptr)) {
        return nullptr;
    }
    std::erase_if(bent_, [&](const auto& entry) {
        return scene.find(entry.first) == scene::Entity{}; // Also those of another scene.
    });
    Bent wanted;
    wanted.shape = shape ? shape->mesh.get() : nullptr;
    wanted.model = model;
    wanted.model_size = model != nullptr ? model->bounds.max - model->bounds.min : Vec3{};
    wanted.rounding = shape ? shape->rounding : 0;
    wanted.smooth = shape && shape->smooth;
    wanted.weights = skin->weights;
    wanted.pose = std::move(pose);
    Bent& bent = bent_[scene.id(entity)];
    if (bent.shape == wanted.shape && bent.model == wanted.model &&
        bent.model_size == wanted.model_size && bent.rounding == wanted.rounding &&
        bent.smooth == wanted.smooth && bent.weights.get() == wanted.weights.get() &&
        bent.pose == wanted.pose) {
        return bent.mesh.vertices.empty() ? nullptr : &bent;
    }
    bent = std::move(wanted);
    if (shape) {
        scene::SkinnedMesh skinned = scene::skinned_mesh_of(*shape, *skin->weights);
        bent.mesh = std::move(skinned.mesh);
        geometry::bend(bent.mesh, skinned.weights, bent.pose);
    } else {
        for (const geometry::MeshData& part : parts_in_place(*model)) {
            const auto first = static_cast<std::uint32_t>(bent.mesh.vertices.size());
            bent.mesh.vertices.insert(bent.mesh.vertices.end(), part.vertices.begin(),
                                      part.vertices.end());
            for (const std::uint32_t index : part.indices) {
                bent.mesh.indices.push_back(first + index);
            }
        }
        if (bent.mesh.vertices.size() != skin->weights->size()) {
            bent.mesh = {};
        }
        geometry::bend(bent.mesh, *skin->weights, bent.pose);
        bent.both_sides = std::ranges::any_of(model->materials, &model::Material::double_sided);
    }
    if (bent.mesh.vertices.empty()) {
        return nullptr;
    }
    bent.low = bent.high = bent.mesh.vertices.front().position;
    for (const geometry::Vertex& vertex : bent.mesh.vertices) {
        const Vec3 p = vertex.position;
        bent.low = {std::min(bent.low.x, p.x), std::min(bent.low.y, p.y),
                    std::min(bent.low.z, p.z)};
        bent.high = {std::max(bent.high.x, p.x), std::max(bent.high.y, p.y),
                     std::max(bent.high.z, p.z)};
    }
    constexpr std::size_t most_indices = 30'000; // Worked out again whenever a bone moves.
    if (shape && bent.mesh.indices.size() <= most_indices) {
        bent.silhouette.emplace(bent.mesh);
    }
    return &bent;
}

const ScenePicker::Modeled* ScenePicker::find_modeled(const scene::ShapeComponent& shape) const {
    if (shape.shape != scene::Shape::Custom) {
        return nullptr;
    }
    return modeled_.get(shape, [](const scene::ShapeComponent& wanted) {
        geometry::MeshData mesh = scene::mesh_of(wanted);
        Vec3 low = mesh.vertices.front().position;
        Vec3 high = low;
        for (const geometry::Vertex& vertex : mesh.vertices) {
            const Vec3 p = vertex.position;
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        geometry::SilhouetteFinder silhouette(mesh);
        return std::optional(Modeled{std::move(mesh), std::move(silhouette), (low + high) * 0.5F});
    });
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
    const Bent* bent = find_bent(scene, entity);
    if (bent != nullptr && bent->silhouette) {
        return bent->silhouette->find(world, eye);
    }
    if (const auto& shape = scene.shape(entity); shape && bent == nullptr) {
        const Modeled* modeled = find_modeled(*shape);
        if (modeled != nullptr) {
            lines = modeled->silhouette.find(world, eye);
        } else if (shape->shape != scene::Shape::Custom) {
            lines = silhouettes_[index_of(shape->shape)].find(world, eye);
        }
    }
    if (const auto& water = scene.components(entity).water; water && !water->endless) {
        const scene::WaterArea area = scene::water_area(*water, world);
        const auto corner = [&](int number, float down) {
            const float x = number == 1 || number == 2 ? area.half_size.x : -area.half_size.x;
            const float z = number >= 2 ? area.half_size.y : -area.half_size.y;
            return area.centre + Vec3{x * area.axis.x - z * area.axis.y, -down,
                                      x * area.axis.y + z * area.axis.x};
        };
        for (int i = 0; i < 4; ++i) {
            lines.emplace_back(corner(i, 0.0F), corner((i + 1) % 4, 0.0F));
            lines.emplace_back(corner(i, area.depth), corner((i + 1) % 4, area.depth));
            lines.emplace_back(corner(i, 0.0F), corner(i, area.depth));
        }
    }
    const model::Model* model = find_model(scene, entity);
    if (model != nullptr || bent != nullptr) {
        // The silhouette of a detailed model would be thousands of lines.
        const auto corner = [&](unsigned bits) {
            const model::Bounds b =
                bent != nullptr ? model::Bounds{bent->low, bent->high} : model->bounds;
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
    if (const Bent* bent = find_bent(scene, entity)) {
        return transform_point(scene.world_matrix(entity), (bent->low + bent->high) * 0.5F);
    }
    const model::Model* model = find_model(scene, entity);
    Vec3 local = model != nullptr ? (model->bounds.min + model->bounds.max) * 0.5F : Vec3{};
    if (const auto& shape = scene.shape(entity); shape && model == nullptr) {
        if (const Modeled* modeled = find_modeled(*shape)) {
            local = modeled->centre;
        }
    }
    return transform_point(scene.world_matrix(entity), local);
}

} // namespace nf
