// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/ray.hpp"
#include "nexforge/scene/scene.hpp"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace nf {

/// Answers what is where in a scene, without the GPU. Uses the same meshes as
/// SceneRenderer.
class ScenePicker {
  public:
    struct Hit {
        scene::Entity entity;
        float distance = 0.0F;
    };

    ScenePicker();

    /// The nearest visible entity that the ray meets.
    [[nodiscard]] std::optional<Hit> pick(const scene::Scene& scene,
                                          const geometry::Ray& ray) const;

    /// The edges to draw as the outline of an entity. None if it has no shape.
    [[nodiscard]] std::vector<std::pair<Vec3, Vec3>> outline(const scene::Scene& scene,
                                                             scene::Entity entity, Vec3 eye) const;

  private:
    std::array<geometry::MeshData, 3> meshes_; ///< Indexed by scene::Shape.
    std::array<geometry::SilhouetteFinder, 3> silhouettes_;
};

/// The mesh of a built-in shape.
[[nodiscard]] geometry::MeshData make_shape(scene::Shape shape);

} // namespace nf
