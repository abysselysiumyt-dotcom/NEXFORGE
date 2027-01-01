// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "vulkan/particle_schedule.hpp"
#include "vulkan/scene_buffers.hpp"

#include <vector>

namespace nf::ray::vulkan {

/// Each particle has so many vectors in the results, and then those of its trail.
inline constexpr std::uint32_t points_per_particle = 4;
inline constexpr std::uint32_t trail_points = 16;

/// Collects what the shaders need to know about emitters.
struct ParticleData {
    std::vector<EmitterData> emitters;
    std::vector<Vec4> values; ///< Operations, rows, curves and formulas.
    std::uint32_t points = 0; ///< So many vectors all results need together.

    /// Adds an emitter, and gives its number. `source` is the number of the emitter that it
    /// begins at. An emitter that is only a source for others needs no `rows`.
    std::uint32_t add(const ParticleEmitter& emitter, const std::vector<ParticleRow>& rows,
                      std::uint32_t for_each, std::uint32_t source_plus_1, bool slow);
};

} // namespace nf::ray::vulkan
