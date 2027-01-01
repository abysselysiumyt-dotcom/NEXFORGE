// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene_renderer/material_cache.hpp"
#include "nexforge/scene_renderer/model_cache.hpp"
#include "nexforge/scene_renderer/picture_cache.hpp"
#include "nexforge/scene_renderer/shape_cache.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace nf {

/// Turns a scene into the list of things a Renderer draws. Owns the meshes of the
/// built-in shapes.
class SceneRenderer {
  public:
    /// The renderer must outlive the result.
    [[nodiscard]] static Result<std::unique_ptr<SceneRenderer>> create(ray::Renderer& renderer);

    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;
    ~SceneRenderer();

    struct Picture {
        std::span<const ray::DrawItem> draws;
        /// Nothing if the scene has no lights, sky or fog. Then Ray uses a light of its own, so
        /// that a scene without lights is not dark.
        std::optional<ray::Lighting> lighting;
        std::span<const ray::ParticleEmitter> particles;
        float time = 0.0F;  ///< For materials that move.
        bool moves = false; ///< Something looks different a moment later.
    };
    /// Everything that a scene shows. The wind has moved the clouds for so many seconds, and
    /// particles and materials have moved for `effect_seconds`. Valid until the next call.
    [[nodiscard]] Picture collect(const scene::Scene& scene, float seconds = 0.0F,
                                  double effect_seconds = 0.0);

    /// Where the models come from. Without a finder, none are shown.
    [[nodiscard]] ModelCache& models() { return models_; }
    [[nodiscard]] MaterialCache& materials() { return materials_; }
    /// The same for the pictures of particles.
    [[nodiscard]] PictureCache& pictures() { return pictures_; }

  private:
    /// Nothing if the mesh does not fit into the GPU's memory.
    [[nodiscard]] std::optional<ray::MeshHandle> mesh_for(const scene::ShapeComponent& shape);
    void add_model(const ModelCache::Model& model, const Mat4& world,
                   const MaterialCache::Material* material);
    explicit SceneRenderer(ray::Renderer& renderer)
        : renderer_(renderer), models_(renderer), materials_(renderer), pictures_(renderer) {}

    ray::Renderer& renderer_;
    std::array<ray::MeshHandle, 3> meshes_; ///< Indexed by scene::Shape.
    ModelCache models_;
    MaterialCache materials_;
    PictureCache pictures_;
    ShapeCache<ray::MeshHandle> modeled_;
    std::vector<ray::DrawItem> draws_;
    std::vector<ray::Light> lights_;
    std::vector<ray::ParticleEmitter> particles_;
};

/// Where a directional light with this world matrix shines to.
[[nodiscard]] Vec3 light_direction(const Mat4& world);

} // namespace nf
