// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_data.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace nf::ray::vulkan {
namespace {

Vec4 with(Vec3 v, float w = 0.0F) { return {v.x, v.y, v.z, w}; }

/// Must match value_of() in particle_motion.glsl.
void write_operation(std::vector<Vec4>& out, const ParticleOperation& operation, std::size_t key) {
    const std::size_t begin = out.size();
    out.push_back({static_cast<float>(operation.op), static_cast<float>(operation.choice),
                   static_cast<float>(key), 0.0F});
    out.resize(out.size() + operation.inputs.size() * 3);
    for (std::size_t i = 0; i < operation.inputs.size(); ++i) {
        const ParticleInput& input = operation.inputs.at(i);
        float first = 0.0F;
        float count = 0.0F;
        const auto next = static_cast<float>(out.size());
        ParticleInput::Mode mode = input.mode;
        if (mode == ParticleInput::Mode::Curve && input.curve.size() < 2) {
            mode = ParticleInput::Mode::Constant; // There is nothing between two points.
        } else if (mode == ParticleInput::Mode::Curve) {
            first = next;
            count = static_cast<float>(input.curve.size());
            for (const Vec3& value : input.curve) {
                out.push_back(with(value));
            }
        } else if (mode == ParticleInput::Mode::Formula) {
            first = next;
            count = static_cast<float>(input.formula.size());
            for (const Vec2& step : input.formula) {
                out.push_back({step.x, step.y, 0.0F, 0.0F});
            }
        }
        const std::size_t at = begin + 1 + i * 3;
        out[at] = {static_cast<float>(mode), first, count, input.together ? 1.0F : 0.0F};
        out[at + 1] =
            with(mode == ParticleInput::Mode::Constant && !input.curve.empty() ? input.curve.front()
                                                                               : input.a);
        out[at + 2] = with(input.b);
    }
}

} // namespace

std::uint32_t ParticleData::add(const ParticleEmitter& emitter,
                                const std::vector<ParticleRow>& rows, std::uint32_t for_each,
                                std::uint32_t source_plus_1, bool slow) {
    EmitterData data;
    data.world = emitter.transform;
    const float life = longest_life(emitter);

    // All operations one after the other, and what they point to behind them.
    std::array<std::uint32_t, 3> counts{};
    std::vector<Vec4> operations;
    std::vector<Vec4> behind;
    constexpr std::size_t operation_size = 13;
    for (std::size_t part = 0; part < counts.size(); ++part) {
        std::size_t key = 0;
        for (const ParticleOperation& operation : emitter.operations) {
            const std::size_t own = operation.op < first_step_op     ? 0
                                    : operation.op < first_moment_op ? 1
                                                                     : 2;
            ++key; // Its place among all, so that a new module changes no random number before it.
            if (own != part) {
                continue;
            }
            ++counts.at(part);
            std::vector<Vec4> one;
            write_operation(one, operation, key);
            // What it points to moves behind all operations.
            for (std::size_t i = 0; i < operation.inputs.size(); ++i) {
                one[1 + i * 3].y += static_cast<float>(behind.size()) - float{operation_size};
            }
            operations.insert(operations.end(), one.begin(), one.begin() + operation_size);
            behind.insert(behind.end(), one.begin() + operation_size, one.end());
        }
    }
    const auto first = static_cast<std::uint32_t>(values.size());
    const auto moved = static_cast<float>(values.size() + operations.size());
    for (std::size_t at = 0; at < operations.size(); at += operation_size) {
        for (std::size_t i = 0; i < 4; ++i) {
            operations[at + 1 + i * 3].y += moved;
        }
    }
    values.insert(values.end(), operations.begin(), operations.end());
    values.insert(values.end(), behind.begin(), behind.end());
    data.program = {first, counts[0], counts[1], counts[2]};

    const std::uint32_t steps = steps_for(emitter, life, slow);
    float ground = 0.0F;
    bool fades = false;
    for (const ParticleOperation& operation : emitter.operations) {
        if (operation.op == ParticleOp::Collision) {
            fades = true;
            ground = operation.inputs[0].a.x;
        }
    }
    // Noise and formulas see this time, and floats are too coarse for days.
    const double time = emitter.time - static_cast<double>(emitter.delay);
    data.clock = {life / static_cast<float>(steps), life,
                  static_cast<float>(std::fmod(time, 3600.0)), fades ? 1.0F : 0.0F};
    const std::uint32_t count = count_of(rows) * std::max(for_each, 1U);
    const std::uint32_t trail = emitter.trail ? trail_points : 0;
    data.sizes = {steps, emitter.seed, count, trail};
    data.places = {points, points_per_particle + trail, static_cast<std::uint32_t>(values.size()),
                   static_cast<std::uint32_t>(rows.size())};
    points += count * data.places[1];
    for (const ParticleRow& row : rows) {
        values.push_back({std::bit_cast<float>(row.count), std::bit_cast<float>(row.together),
                          std::bit_cast<float>(row.newest), std::bit_cast<float>(row.burst)});
        values.push_back({row.age, row.step, 0.0F, 0.0F});
    }
    if (emitter.source && source_plus_1 > 0) {
        data.source = {source_plus_1, emitter.source->along ? 1U : 0U, std::max(for_each, 1U), 0U};
        data.inherit = {emitter.source->along ? 1.0F / std::max(emitter.source->count, 0.01F)
                                              : 0.0F,
                        emitter.source->speed, 0.0F, 0.0F};
    }
    if (const auto& sprite = emitter.sprite) {
        data.sprite = {sprite->glow, sprite->additive, sprite->stretch, ground};
        data.look = {static_cast<std::uint32_t>(sprite->look), std::max(sprite->columns, 1U),
                     std::max(sprite->rows, 1U), 0U};
    }
    if (const auto& tail = emitter.trail) {
        data.trail = {tail->length, tail->width, tail->glow, tail->additive};
    }
    emitters.push_back(data);
    return static_cast<std::uint32_t>(emitters.size() - 1);
}

} // namespace nf::ray::vulkan
