// SPDX-License-Identifier: Apache-2.0
#include "vulkan/particle_schedule.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace nf;
using namespace nf::ray;
using namespace nf::ray::vulkan;
using doctest::Approx;

namespace {

/// The ages of all particles that could still live, found by counting from the beginning.
std::vector<double> ages_by_counting(const ParticleEmitter& e, double life) {
    std::vector<double> ages;
    const double time = e.time - static_cast<double>(e.delay);
    for (int i = 0; e.rate > 0.0F; ++i) {
        const double born = i / static_cast<double>(e.rate);
        if (born > time || (!e.repeat && born >= static_cast<double>(e.duration))) {
            break;
        }
        if (time - born < life) {
            ages.push_back(time - born);
        }
    }
    for (const ParticleBurst& burst : e.bursts) {
        for (int cycle = 0;; ++cycle) {
            const double born =
                static_cast<double>(burst.time) + cycle * static_cast<double>(e.duration);
            if (born > time || (!e.repeat && cycle > 0)) {
                break;
            }
            if (time - born < life) {
                ages.insert(ages.end(), burst.count, time - born);
            }
        }
    }
    std::ranges::sort(ages);
    return ages;
}

/// As the shader does it.
std::vector<double> ages_of(const ParticleEmitter& e, double life) {
    std::vector<double> ages;
    for (const ParticleRow& row : schedule(e, static_cast<float>(life))) {
        for (std::uint32_t i = 0; i < row.count; ++i) {
            const std::uint32_t back = row.together == 0 ? i : i / row.together;
            ages.push_back(static_cast<double>(row.age + static_cast<float>(back) * row.step));
        }
    }
    std::ranges::sort(ages);
    return ages;
}

ParticleInput value(float number) { return {.a = {number, number, number}}; }

} // namespace

TEST_CASE("Exactly the particles that can live are drawn, with their true ages") {
    std::mt19937 random(5);
    const auto number = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    int alive = 0;
    for (int i = 0; i < 3000; ++i) {
        ParticleEmitter e;
        e.time = static_cast<double>(number(-0.5F, 12.0F));
        e.rate = i % 3 == 0 ? 0.0F : number(0.2F, 80.0F);
        for (int k = i % 4; k < 2; ++k) {
            e.bursts.push_back({static_cast<std::uint32_t>(number(1, 20)), number(0, 2)});
        }
        e.duration = number(0.1F, 5.0F);
        e.delay = i % 4 == 0 ? number(0, 2) : 0.0F;
        e.repeat = i % 5 != 0;
        const double life = static_cast<double>(number(0.05F, 8.0F));
        const auto expected = ages_by_counting(e, life);
        const auto actual = ages_of(e, life);
        CAPTURE(i);
        REQUIRE(actual.size() == expected.size());
        for (std::size_t k = 0; k < actual.size(); ++k) {
            REQUIRE(actual[k] == Approx(expected[k]).epsilon(0.001).scale(1.0));
        }
        alive += actual.empty() ? 0 : 1;
    }
    CHECK(alive > 1500);
}

TEST_CASE("Effects are exact after many hours, and never too many") {
    ParticleEmitter e;
    e.rate = 1000.0F;
    e.time = 100.0 * 3600.0 + 0.0005;
    REQUIRE(schedule(e, 1.0F).size() == 1);
    CHECK(schedule(e, 1.0F)[0].age == Approx(0.0005F).epsilon(0.01));
    CHECK(schedule(e, 1.0F)[0].count == 1000);
    e.rate = 20000.0F;
    e.bursts = {{20000, 0.0F}, {20000, 0.5F}};
    CHECK(count_of(schedule(e, 120.0F)) <= max_particles);
    CHECK(count_of(schedule(e, 120.0F)) > max_particles / 2);
    CHECK(schedule(e, 0.0F).empty());
}

TEST_CASE("Particles stay within the ball that is used to leave them out") {
    std::mt19937 random(9);
    const auto number = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    for (int i = 0; i < 2000; ++i) {
        ParticleEmitter e;
        e.transform = translation({1, 2, 3}) * scaling({2, 2, 2});
        const float life = number(0.1F, 3);
        const float speed = number(0, 8);
        const float gravity = number(-10, 10);
        const float strength = number(0, 2);
        const Vec3 area{number(0, 3), 0, number(0, 3)};
        e.operations = {{ParticleOp::Initialize, 0, {value(life), value(0.1F)}},
                        {ParticleOp::BoxLocation, 0, {ParticleInput{.a = area}}},
                        {ParticleOp::ConeVelocity, 0, {value(speed), value(180)}},
                        {ParticleOp::Gravity, 0, {value(gravity)}},
                        {ParticleOp::Wobble, 0, {value(strength)}}};
        e.sprite.emplace();
        CHECK(longest_life(e) == life);
        CHECK(steps_for(e, life, false) == 1); // Even forces need no steps.
        const Ball ball = reach_of(e);
        // The formulas of the shader, without drag.
        const Vec3 way = normalise(Vec3{number(-1, 1), number(-1, 1), number(-1, 1)});
        Vec3 wobble;
        for (float* axis : {&wobble.x, &wobble.y, &wobble.z}) {
            const float often = number(1.5F, 4.5F);
            const float phase = number(0, 6.28F);
            *axis = strength * (std::sin(life * often + phase) - std::sin(phase)) / often;
        }
        const Vec3 place = Vec3{area.x * 0.5F, 0, area.z * 0.5F} + way * (speed * life) + wobble +
                           Vec3{0, -0.5F * gravity * life * life, 0};
        CHECK(length(transform_point(e.transform, place) - ball.centre) <= ball.radius);
        // Nobody knows where a formula leads.
        e.operations.push_back({ParticleOp::SetValue, 1, {}});
        e.operations.back().inputs[0].mode = ParticleInput::Mode::Formula;
        CHECK(std::isinf(reach_of(e).radius));
    }
}
