// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "vulkan/culling.hpp"

#include <cstdint>
#include <limits>
#include <vector>

// Which particles exist at a time. The rest is up to particles.comp.
namespace nf::ray::vulkan {

/// Most particles that one emitter shows at once.
inline constexpr std::uint32_t max_particles = 100000;

/// Some particles in a row, whose names and ages follow from their place in it.
struct ParticleRow {
    std::uint32_t count = 0;
    /// How many appear together. 0 for a stream, where they appear one after the other.
    std::uint32_t together = 0;
    std::uint32_t newest = 0; ///< The number of the newest one, or of the newest burst.
    std::uint32_t burst = 0;  ///< Which of ParticleEmitter::bursts.
    float age = 0.0F;         ///< Of the newest.
    float step = 0.0F;        ///< How much older each next one is.
};
/// Those that could still live if they get `life` seconds old.
[[nodiscard]] std::vector<ParticleRow> schedule(const ParticleEmitter& emitter, float life);
[[nodiscard]] std::uint32_t count_of(const std::vector<ParticleRow>& rows);

/// No particle ever leaves this. An infinite radius if nobody can tell. Not for emitters with a
/// source.
[[nodiscard]] Ball reach_of(const ParticleEmitter& emitter);

/// In how many steps the way of a particle is worked out. One is exact if only even forces pull.
[[nodiscard]] std::uint32_t steps_for(const ParticleEmitter& emitter, float life, bool slow);

/// The largest absolute value that an input can have.
[[nodiscard]] float largest(const ParticleInput& input);

} // namespace nf::ray::vulkan
