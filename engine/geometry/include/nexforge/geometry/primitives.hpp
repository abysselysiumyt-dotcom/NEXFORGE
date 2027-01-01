// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/geometry/mesh_data.hpp"

#include <cstdint>

// All shapes are centred on the origin. Sizes are in metres and must be positive.
namespace nf::geometry {

/// Has separate vertices per face, so that the edges are sharp.
[[nodiscard]] MeshData make_cube(float size = 1.0F);

/// Lies in the XZ plane and faces up. It is visible from above only.
[[nodiscard]] MeshData make_plane(float width = 1.0F, float depth = 1.0F);

/// A globe-style grid. `segments` go around (at least 3), `rings` go from pole to
/// pole (at least 2); smaller values are raised to these.
/// A texture goes around it twice, so that it is not stretched.
[[nodiscard]] MeshData make_sphere(float radius = 0.5F, std::uint32_t segments = 48,
                                   std::uint32_t rings = 24);

} // namespace nf::geometry
