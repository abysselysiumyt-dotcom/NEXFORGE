// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/ray.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene_renderer/model_cache.hpp"
#include "nexforge/scene_renderer/shape_cache.hpp"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace nf {

/// Answers what is where in a scene, without asking the GPU. Uses the same meshes as
/// SceneRenderer.
class ScenePicker {
  public:
    struct Hit {
        scene::Entity entity;
        float distance = 0.0F;
    };

    /// `models` must outlive the picker. Without it, models are ignored.
    explicit ScenePicker(ModelCache* models = nullptr);

    /// The nearest visible entity that the ray meets.
    [[nodiscard]] std::optional<Hit> pick(const scene::Scene& scene,
                                          const geometry::Ray& ray) const;

    /// The edges to draw as the outline of an entity. None if it is not visible. A model
    /// gets the box around it.
    [[nodiscard]] std::vector<std::pair<Vec3, Vec3>> outline(const scene::Scene& scene,
                                                             scene::Entity entity, Vec3 eye) const;

    /// The middle of what an entity shows, or its position if that is nothing.
    [[nodiscard]] Vec3 centre(const scene::Scene& scene, scene::Entity entity) const;

    /// Forgets modeled shapes that were not asked for since the last time.
    void sweep() { modeled_.sweep(); }

  private:
    [[nodiscard]] const model::Model* find_model(const scene::Scene& scene,
                                                 scene::Entity entity) const;

    struct Modeled {
        geometry::MeshData mesh;
        geometry::SilhouetteFinder silhouette;
        Vec3 centre; ///< Of the box around it.
    };
    [[nodiscard]] const Modeled* find_modeled(const scene::ShapeComponent& shape) const;

    ModelCache* models_;
    mutable ShapeCache<Modeled> modeled_;      ///< Filled when something is asked.
    std::array<geometry::MeshData, 3> meshes_; ///< Indexed by scene::Shape.
    std::array<geometry::SilhouetteFinder, 3> silhouettes_;
};

/// The mesh of a built-in shape.
[[nodiscard]] geometry::MeshData make_shape(scene::Shape shape);

} // namespace nf
