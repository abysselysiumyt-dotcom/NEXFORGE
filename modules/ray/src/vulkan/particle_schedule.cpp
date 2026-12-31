// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_schedule.hpp"

#include <algorithm>
#include <cmath>

namespace nf::ray::vulkan {

ParticleSchedule schedule(const ParticleEmitter& emitter) {
    ParticleSchedule result;
    // With doubles, since floats would stutter after an hour.
    const double time = emitter.time - static_cast<double>(emitter.delay);
    const double longest = static_cast<double>(emitter.lifetime) *
                           (1.0 + static_cast<double>(emitter.lifetime_spread));
    const double duration = std::max(static_cast<double>(emitter.duration), 0.01);
    if (!(time >= 0.0) || !(longest > 0.0)) {
        return result;
    }
    if (emitter.rate > 0.0F) {
        const double rate = static_cast<double>(emitter.rate);
        double newest = std::floor(time * rate);
        if (!emitter.repeat) {
            newest = std::min(newest, std::ceil(duration * rate) - 1.0);
        }
        const double age = time - newest / rate;
        if (age < longest) {
            const double alive = std::min(std::floor((longest - age) * rate) + 1.0, newest + 1.0);
            result.stream_count =
                static_cast<std::uint32_t>(std::min(alive, static_cast<double>(max_particles)));
            // Only their order counts, so numbers may begin anew after billions.
            result.stream_newest = static_cast<std::uint32_t>(static_cast<std::uint64_t>(newest));
            result.stream_age = static_cast<float>(std::max(age, 0.0));
            result.stream_step = static_cast<float>(1.0 / rate);
        }
    }
    if (emitter.burst > 0) {
        const double newest = emitter.repeat ? std::floor(time / duration) : 0.0;
        const double age = time - newest * duration;
        if (age < longest) {
            const double alive =
                std::min(std::floor((longest - age) / duration) + 1.0, newest + 1.0);
            const double space = (max_particles - result.stream_count) / emitter.burst;
            result.burst_count = static_cast<std::uint32_t>(std::min(alive, space));
            result.burst_newest = static_cast<std::uint32_t>(static_cast<std::uint64_t>(newest));
            result.burst_age = static_cast<float>(std::max(age, 0.0));
            result.burst_step = static_cast<float>(duration);
        }
    }
    return result;
}

Ball reach_of(const ParticleEmitter& emitter) {
    const float life = emitter.lifetime * (1.0F + emitter.lifetime_spread);
    const float speed = std::abs(emitter.speed) * (1.0F + emitter.speed_spread);
    // Drag only makes the ways shorter. A wobble goes at most twice its strength divided by how
    // fast it changes, along each of three axes.
    const float way =
        speed * life + 0.5F * std::abs(emitter.gravity) * life * life + emitter.turbulence * 2.4F;
    const float size =
        std::max(emitter.size_start, emitter.size_end) * (1.0F + emitter.size_spread);
    const float fastest = speed + std::abs(emitter.gravity) * life + emitter.turbulence * 1.8F +
                          std::abs(emitter.orbit) * (way + length(emitter.area));
    const Ball ball{{}, length(emitter.area) * 0.5F + way + size + fastest * emitter.stretch};
    return transformed(ball, emitter.transform);
}

} // namespace nf::ray::vulkan
