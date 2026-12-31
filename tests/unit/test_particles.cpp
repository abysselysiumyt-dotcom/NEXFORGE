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
std::vector<double> ages_by_counting(const ParticleEmitter& e) {
    std::vector<double> ages;
    const double life =
        static_cast<double>(e.lifetime) * (1.0 + static_cast<double>(e.lifetime_spread));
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
    for (int cycle = 0; e.burst > 0; ++cycle) {
        const double born = cycle * static_cast<double>(e.duration);
        if (born > time || (!e.repeat && cycle > 0)) {
            break;
        }
        if (time - born < life) {
            ages.insert(ages.end(), e.burst, time - born);
        }
    }
    std::ranges::sort(ages);
    return ages;
}

/// As the shader does it.
std::vector<double> ages_of(const ParticleEmitter& e) {
    const ParticleSchedule now = schedule(e);
    std::vector<double> ages;
    for (std::uint32_t i = 0; i < now.stream_count; ++i) {
        ages.push_back(
            static_cast<double>(now.stream_age + static_cast<float>(i) * now.stream_step));
    }
    for (std::uint32_t i = 0; i < now.burst_count * e.burst; ++i) {
        ages.push_back(
            static_cast<double>(now.burst_age + static_cast<float>(i / e.burst) * now.burst_step));
    }
    std::ranges::sort(ages);
    return ages;
}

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
        e.burst = i % 2 == 0 ? static_cast<std::uint32_t>(number(1, 20)) : 0U;
        e.duration = number(0.1F, 5.0F);
        e.delay = i % 4 == 0 ? number(0, 2) : 0.0F;
        e.repeat = i % 5 != 0;
        e.lifetime = number(0.05F, 4.0F);
        e.lifetime_spread = number(0, 1);
        const auto expected = ages_by_counting(e);
        const auto actual = ages_of(e);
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
    e.lifetime = 1.0F;
    e.time = 100.0 * 3600.0 + 0.0005;
    CHECK(schedule(e).stream_age == Approx(0.0005F).epsilon(0.01));
    CHECK(schedule(e).stream_count == 1000);
    e.rate = 20000.0F;
    e.lifetime = 120.0F;
    e.burst = 20000;
    CHECK(schedule(e).instances(e.burst) == max_particles);
    e.lifetime = 0.0F;
    CHECK(schedule(e).instances(e.burst) == 0);
}

TEST_CASE("Particles stay within the ball that is used to leave them out") {
    std::mt19937 random(9);
    const auto number = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    for (int i = 0; i < 2000; ++i) {
        ParticleEmitter e;
        e.transform = translation({1, 2, 3}) * scaling({2, 2, 2});
        e.lifetime = number(0.1F, 3);
        e.speed = number(0, 8);
        e.gravity = number(-10, 10);
        e.turbulence = number(0, 2);
        e.area = {number(0, 3), 0, number(0, 3)};
        const Ball ball = reach_of(e);
        // The formulas of the shader, without drag.
        const float age = e.lifetime;
        const Vec3 way = normalise(Vec3{number(-1, 1), number(-1, 1), number(-1, 1)});
        Vec3 wobble;
        for (float* axis : {&wobble.x, &wobble.y, &wobble.z}) {
            const float often = number(1.5F, 4.5F);
            const float phase = number(0, 6.28F);
            *axis = e.turbulence * (std::sin(age * often + phase) - std::sin(phase)) / often;
        }
        const Vec3 place = Vec3{e.area.x * 0.5F, 0, e.area.z * 0.5F} + way * (e.speed * age) +
                           wobble + Vec3{0, -0.5F * e.gravity * age * age, 0};
        CHECK(length(transform_point(e.transform, place) - ball.centre) <= ball.radius);
    }
}
