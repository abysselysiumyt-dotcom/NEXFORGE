// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"

#include <cstdint>
#include <vector>

namespace nf::geometry {

struct Vertex {
    Vec3 position;
    Vec3 normal;                   ///< Length 1.
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light. Multiplied with the object's colour.
    Vec2 uv{};                     ///< From 0 to 1 over a texture, starting at its top left.
};

/// A triangle mesh in main memory. Every three indices form one triangle, which
/// is counter-clockwise when seen from outside.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

/// Checks that the mesh can be drawn safely: it is not empty, has whole
/// triangles, refers only to vertices that exist, and has finite numbers.
[[nodiscard]] Status validate(const MeshData& mesh);

} // namespace nf::geometry
