// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/ray/renderer.hpp"
#include "vulkan/culling.hpp"

#include <cstdint>

// Which particles exist at a time. The rest is up to particle.vert.
namespace nf::ray::vulkan {

/// Most particles that one emitter shows at once.
inline constexpr std::uint32_t max_particles = 100000;

struct ParticleSchedule {
    std::uint32_t stream_count = 0;  ///< Those that could still live, the newest first.
    std::uint32_t stream_newest = 0; ///< Its number, counted from the first one ever.
    float stream_age = 0.0F;         ///< Of the newest one, in seconds.
    float stream_step = 0.0F;        ///< Between two.
    std::uint32_t burst_count = 0;   ///< Bursts that could still live, the newest first.
    std::uint32_t burst_newest = 0;
    float burst_age = 0.0F;
    float burst_step = 0.0F;

    [[nodiscard]] std::uint32_t instances(std::uint32_t burst_size) const {
        return stream_count + burst_count * burst_size;
    }
};
[[nodiscard]] ParticleSchedule schedule(const ParticleEmitter& emitter);

/// No particle ever leaves this.
[[nodiscard]] Ball reach_of(const ParticleEmitter& emitter);

} // namespace nf::ray::vulkan
