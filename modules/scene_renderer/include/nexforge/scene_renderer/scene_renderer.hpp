// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "nexforge/scene/scene.hpp"

#include <array>
#include <memory>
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

    /// One item for each entity that has a shape. Valid until the next call.
    [[nodiscard]] std::span<const ray::DrawItem> collect(const scene::Scene& scene);

  private:
    explicit SceneRenderer(ray::Renderer& renderer) : renderer_(renderer) {}

    ray::Renderer& renderer_;
    std::array<ray::MeshHandle, 3> meshes_; ///< Indexed by scene::Shape.
    std::vector<ray::DrawItem> draws_;
};

} // namespace nf
