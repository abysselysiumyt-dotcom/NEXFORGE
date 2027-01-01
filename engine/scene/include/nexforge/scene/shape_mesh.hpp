// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

namespace nf::scene {

/// What a shape looks like, for drawing, picking and physics. Built-in shapes ignore everything
/// but their kind.
[[nodiscard]] geometry::MeshData mesh_of(const ShapeComponent& shape);

/// How much room a shape takes in the world, in cubic metres. A plane takes none, and for a shape
/// with holes the result means little.
[[nodiscard]] float volume_of(const ShapeComponent& shape, const Mat4& world);

/// The mesh with which to start modeling: that of the shape itself, or one like a built-in
/// shape. Gives the same MeshRef for the same built-in shape every time.
[[nodiscard]] MeshRef modeled(const ShapeComponent& shape);

} // namespace nf::scene
