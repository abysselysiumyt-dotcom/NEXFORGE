// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace nf::ray::vulkan {

enum class MaterialStage {
    Colour,       ///< What is seen.
    Shadow,       ///< Only leaves out the holes.
    Vertex,       ///< Moves the surface.
    ShadowVertex, ///< The same for its shadow.
};

/// Puts the code of a material into shaders/material.glsl or material_vertex.glsl, and makes SPIR-V
/// of it. Takes some hundredths of a second.
[[nodiscard]] Result<std::vector<std::uint32_t>> compile_material(std::string_view code,
                                                                  MaterialStage stage);

} // namespace nf::ray::vulkan
