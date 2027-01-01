// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene/water.hpp"
#include "nexforge/scene_renderer/effect_cache.hpp"
#include "nexforge/scene_renderer/material_cache.hpp"
#include "nexforge/scene_renderer/model_cache.hpp"
#include "nexforge/scene_renderer/picture_cache.hpp"
#include "nexforge/scene_renderer/shape_cache.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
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
        std::span<const ray::Water> waters;
        float time = 0.0F;  ///< For materials that move.
        bool moves = false; ///< Something looks different a moment later.
    };
    /// Everything that a scene shows. The wind has moved the clouds for so many seconds, and
    /// particles and materials have moved for `effect_seconds`. Valid until the next call.
    [[nodiscard]] Picture collect(const scene::Scene& scene, float seconds = 0.0F,
                                  double effect_seconds = 0.0);

    /// Shows how strongly the points of an object follow one of its bones, as colours. The number
    /// is that of SkinComponent::bones.
    struct WeightView {
        scene::EntityId object;
        std::uint32_t bone = 0;
    };
    std::optional<WeightView> weight_view;
    /// This one is not bent, for example while its shape is being modeled.
    scene::EntityId at_rest;

    /// On the water, while a scene is played.
    std::vector<scene::Ripples> ripples;

    /// Where the models come from. Without a finder, none are shown.
    [[nodiscard]] ModelCache& models() { return models_; }
    [[nodiscard]] MaterialCache& materials() { return materials_; }
    /// The same for the pictures of particles.
    [[nodiscard]] PictureCache& pictures() { return pictures_; }
    /// And for effects that are files.
    [[nodiscard]] EffectCache& effects() { return effects_; }

  private:
    struct Bent;
    /// Nothing if the mesh does not fit into the GPU's memory.
    [[nodiscard]] std::optional<ray::MeshHandle> mesh_for(const scene::ShapeComponent& shape);
    void add_model(const ModelCache::Model& model, const Mat4& world,
                   const MaterialCache::Material* material, const Bent* bent);
    /// The meshes of an object that bones bend.
    struct Bent {
        // What they were made of.
        scene::MeshRef shape;
        bool smooth = false;
        int rounding = 0;
        std::vector<ray::MeshHandle> model; ///< Those of the model at rest.
        scene::WeightsRef weights;
        /// One for a shape, or one for each part of a model. Empty if it could not be made.
        std::vector<ray::MeshHandle> meshes;
        bool used = false;
    };
    /// Null if the object is not bent, or cannot be.
    [[nodiscard]] const Bent* bent_for(const scene::Scene& scene, scene::Entity entity,
                                       const ModelCache::Model* model);
    void release(const Bent& bent);
    explicit SceneRenderer(ray::Renderer& renderer)
        : renderer_(renderer), models_(renderer), materials_(renderer), pictures_(renderer) {}

    ray::Renderer& renderer_;
    std::array<ray::MeshHandle, 3> meshes_; ///< Indexed by scene::Shape.
    ModelCache models_;
    MaterialCache materials_;
    PictureCache pictures_;
    EffectCache effects_;
    ShapeCache<ray::MeshHandle> modeled_;
    std::unordered_map<scene::EntityId, Bent, scene::EntityIdHash> bent_;
    std::vector<ray::DrawItem> draws_;
    std::vector<ray::Light> lights_;
    std::vector<ray::ParticleEmitter> particles_;
    std::vector<ray::Water> waters_;
};

/// Where a directional light with this world matrix shines to.
[[nodiscard]] Vec3 light_direction(const Mat4& world);

} // namespace nf
