// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_schedule.hpp"

#include <algorithm>
#include <cmath>

namespace nf::ray {

float longest_life(const ParticleEmitter& emitter) {
    for (const ParticleOperation& operation : emitter.operations) {
        if (operation.op == ParticleOp::Initialize) {
            // A formula can give anything. Nobody waits longer than this.
            return std::clamp(vulkan::largest(operation.inputs[0]), 0.0F, 120.0F);
        }
    }
    return 1.0F;
}

} // namespace nf::ray

namespace nf::ray::vulkan {
namespace {

constexpr float unknown = std::numeric_limits<float>::infinity();

float largest_part(Vec3 v) { return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)}); }

bool constant(const ParticleInput& input) {
    return input.mode == ParticleInput::Mode::Constant || input.mode == ParticleInput::Mode::Random;
}

} // namespace

float largest(const ParticleInput& input) {
    switch (input.mode) {
    case ParticleInput::Mode::Constant:
        return largest_part(input.a);
    case ParticleInput::Mode::Random:
        return std::max(largest_part(input.a), largest_part(input.b));
    case ParticleInput::Mode::Curve: {
        float most = 0.0F;
        for (const Vec3& value : input.curve) {
            most = std::max(most, largest_part(value));
        }
        return most;
    }
    case ParticleInput::Mode::Formula:
        break;
    }
    return unknown;
}

std::vector<ParticleRow> schedule(const ParticleEmitter& emitter, float life) {
    std::vector<ParticleRow> rows;
    // With doubles, since floats would stutter after an hour.
    const double time = emitter.time - static_cast<double>(emitter.delay);
    const double longest = static_cast<double>(life);
    const double duration = std::max(static_cast<double>(emitter.duration), 0.01);
    if (!(time >= 0.0) || !(longest > 0.0)) {
        return rows;
    }
    std::uint32_t left = max_particles;
    if (emitter.rate > 0.0F) {
        const double rate = static_cast<double>(emitter.rate);
        double newest = std::floor(time * rate);
        if (!emitter.repeat) {
            newest = std::min(newest, std::ceil(duration * rate) - 1.0);
        }
        const double age = time - newest / rate;
        if (age < longest && newest >= 0.0) {
            const double alive = std::min(std::floor((longest - age) * rate) + 1.0, newest + 1.0);
            ParticleRow& row = rows.emplace_back();
            row.count = static_cast<std::uint32_t>(std::min(alive, static_cast<double>(left)));
            // Only their order counts, so numbers may begin anew after billions.
            row.newest = static_cast<std::uint32_t>(static_cast<std::uint64_t>(newest));
            row.age = static_cast<float>(std::max(age, 0.0));
            row.step = static_cast<float>(1.0 / rate);
            left -= row.count;
        }
    }
    for (std::size_t i = 0; i < emitter.bursts.size(); ++i) {
        const ParticleBurst& burst = emitter.bursts[i];
        const double since = time - static_cast<double>(burst.time);
        if (burst.count == 0 || since < 0.0) {
            continue;
        }
        const double newest = emitter.repeat ? std::floor(since / duration) : 0.0;
        const double age = since - newest * duration;
        if (age >= longest) {
            continue;
        }
        const double alive = std::min(std::floor((longest - age) / duration) + 1.0, newest + 1.0);
        const double bursts = std::min(alive, static_cast<double>(left / burst.count));
        if (bursts < 1.0) {
            continue;
        }
        ParticleRow& row = rows.emplace_back();
        row.count = static_cast<std::uint32_t>(bursts) * burst.count;
        row.together = burst.count;
        row.newest = static_cast<std::uint32_t>(static_cast<std::uint64_t>(newest));
        row.burst = static_cast<std::uint32_t>(i);
        row.age = static_cast<float>(std::max(age, 0.0));
        row.step = static_cast<float>(duration);
        left -= row.count;
    }
    return rows;
}

std::uint32_t count_of(const std::vector<ParticleRow>& rows) {
    std::uint32_t count = 0;
    for (const ParticleRow& row : rows) {
        count += row.count;
    }
    return count;
}

std::uint32_t steps_for(const ParticleEmitter& emitter, float life, bool slow) {
    bool even = true;
    for (const ParticleOperation& operation : emitter.operations) {
        if (operation.op < first_step_op || operation.op >= first_moment_op) {
            continue;
        }
        const bool simple = operation.op == ParticleOp::Gravity ||
                            operation.op == ParticleOp::Acceleration ||
                            operation.op == ParticleOp::Drag || operation.op == ParticleOp::Wind;
        even = even && simple && constant(operation.inputs[0]) && constant(operation.inputs[1]);
    }
    if (even) {
        return 1;
    }
    return static_cast<std::uint32_t>(
        std::clamp(std::ceil(life * 30.0F), 8.0F, slow ? 40.0F : 120.0F));
}

Ball reach_of(const ParticleEmitter& emitter) {
    const float life = longest_life(emitter);
    float size = 0.1F;
    float grows = 1.0F;
    float begin = 0.0F;
    float speed = 0.0F;
    float push = 0.0F;
    float extra = 0.0F; // Besides where the forces take it.
    float turns = 0.0F;
    for (const ParticleOperation& operation : emitter.operations) {
        const auto most = [&operation](std::size_t input) {
            return largest(operation.inputs.at(input));
        };
        constexpr float corner = 1.7321F; // From the middle of a box of this half size.
        switch (operation.op) {
        case ParticleOp::Initialize:
            size = most(1);
            break;
        case ParticleOp::BoxLocation:
            begin += most(0) * 0.5F * corner;
            break;
        case ParticleOp::SphereLocation:
            begin += most(0);
            break;
        case ParticleOp::RingLocation:
        case ParticleOp::CylinderLocation:
            begin += most(0) + most(1);
            break;
        case ParticleOp::AddVelocity:
            speed += most(0) * corner;
            break;
        case ParticleOp::ConeVelocity:
        case ParticleOp::PointVelocity:
            speed += most(0);
            break;
        case ParticleOp::Gravity:
            push += most(0);
            break;
        case ParticleOp::Acceleration:
            push += most(0) * corner;
            break;
        case ParticleOp::CurlNoise:
            push += most(0) * 3.0F;
            break;
        case ParticleOp::Vortex:
            push += most(0) + most(1);
            break;
        case ParticleOp::PointAttraction:
            push += most(0);
            break;
        case ParticleOp::Wind:
            // It gets at most as fast as the wind.
            extra += most(0) * corner * life;
            break;
        case ParticleOp::Wobble:
            // A wobble goes at most twice its strength divided by how fast it changes, along
            // each of three axes.
            extra += most(0) * 2.4F;
            break;
        case ParticleOp::Orbit:
            turns += radians(most(0));
            break;
        case ParticleOp::SizeOverLife:
            grows *= most(0);
            break;
        case ParticleOp::SizeBySpeed:
            grows *= std::max(most(0), most(1));
            break;
        case ParticleOp::SetValue:
            if (operation.choice <= 1) {
                extra += most(0) * corner;
            } else if (operation.choice == 2) {
                extra += most(0) * corner * life;
            } else if (operation.choice == 3) {
                size = std::max(size, most(0));
            }
            break;
        default:
            break; // These only slow things down or change how they look.
        }
    }
    // Drag only makes the ways shorter.
    const float way = begin + speed * life + 0.5F * push * life * life + extra;
    const float fastest = speed + push * life + extra + turns * way;
    const float stretch = emitter.sprite ? emitter.sprite->stretch : 0.0F;
    const float wide = emitter.trail ? std::max(emitter.trail->width, 1.0F) : 1.0F;
    const float radius = way + size * grows * wide + fastest * stretch;
    if (!std::isfinite(radius)) {
        return {{}, unknown};
    }
    return transformed({{}, radius}, emitter.transform);
}

} // namespace nf::ray::vulkan
