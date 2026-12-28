// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include "nexforge/scene_renderer/scene_picker.hpp"

namespace nf {
namespace {

std::size_t index_of(scene::Shape shape) { return static_cast<std::size_t>(shape); }

} // namespace

Result<std::unique_ptr<SceneRenderer>> SceneRenderer::create(ray::Renderer& renderer) {
    std::unique_ptr<SceneRenderer> result(new SceneRenderer(renderer));
    for (const auto shape : {scene::Shape::Cube, scene::Shape::Sphere, scene::Shape::Plane}) {
        const auto mesh = renderer.create_mesh(make_shape(shape));
        if (!mesh) {
            return mesh.error();
        }
        result->meshes_[index_of(shape)] = mesh.value();
    }
    return result;
}

SceneRenderer::~SceneRenderer() {
    for (const ray::MeshHandle mesh : meshes_) {
        if (mesh != ray::MeshHandle{}) {
            (void)renderer_.destroy_mesh(mesh);
        }
    }
}

std::span<const ray::DrawItem> SceneRenderer::collect(const scene::Scene& scene) {
    draws_.clear();
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        if (const auto& shape = scene.shape(entity)) {
            draws_.push_back({meshes_[index_of(shape->shape)], world, shape->colour, true});
        }
    });
    return draws_;
}

} // namespace nf
