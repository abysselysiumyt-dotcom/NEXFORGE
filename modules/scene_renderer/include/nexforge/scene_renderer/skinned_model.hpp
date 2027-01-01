// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/skin.hpp"
#include "nexforge/model/model.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene_renderer/model_cache.hpp"

#include <optional>
#include <vector>

// What bones bend, whether it is a shape or an imported model.
namespace nf {

/// The meshes of all parts of a model, in its space.
[[nodiscard]] std::vector<geometry::MeshData> parts_in_place(const model::Model& model);

/// The points of an entity that have weights: those of its shape, or the vertices of its model,
/// part after part. Nothing if it shows neither. `models` may be null.
[[nodiscard]] std::optional<geometry::Surface>
skin_surface(const scene::Scene& scene, scene::Entity entity, ModelCache* models);

} // namespace nf
