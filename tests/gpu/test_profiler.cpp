// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numeric>
#include <utility>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

TEST_CASE("A report says which parts of a frame took how long, and what was drawn") {
    const auto renderer = make_renderer();
    CHECK_FALSE(renderer->report().has_value());
    const auto cube = renderer->create_mesh(geometry::make_cube()).value();
    const std::array draws{ray::DrawItem{cube, translation({0, 0, 0})},
                           ray::DrawItem{cube, translation({2, 0, 0})}};
    std::array<ray::Light, 1> lights;
    lights[0].direction = normalise(Vec3{-0.3F, -0.8F, -0.4F});
    lights[0].shadows = true;
    ray::FrameInput input;
    input.extent = {320, 240};
    input.draws = draws;
    input.view_projection =
        perspective(radians(60.0F), 4.0F / 3.0F, 0.1F) * look_at({0, 1, 6}, {0, 1, 0}, {0, 1, 0});
    auto& lighting = input.lighting.emplace();
    lighting.lights = lights;
    lighting.sky.emplace().sun = 0;
    lighting.sky->clouds.emplace();

    const auto part = [&](ray::GpuPart wanted) {
        return renderer->report()->gpu_parts->at(static_cast<std::size_t>(wanted));
    };
    const auto start = std::chrono::steady_clock::now();
    const auto render = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            const auto outcome = renderer->render(input);
            REQUIRE(outcome.ok());
        }
    };
    render(3);
    REQUIRE(renderer->report().has_value());
    CHECK(renderer->report()->frame == 1);
    REQUIRE(renderer->report()->gpu_parts.has_value());
    CHECK(part(ray::GpuPart::Sky) > 0.0F);
    CHECK(part(ray::GpuPart::Clouds) > 0.0F);
    CHECK(part(ray::GpuPart::Shadows) > 0.0F);
    CHECK(part(ray::GpuPart::Objects) > 0.0F);
    // The main picture gets the interface, and all of the rest that is not an object.
    CHECK(part(ray::GpuPart::Interface) > 0.0F);
    CHECK(part(ray::GpuPart::Background) == 0.0F);
    const auto& parts = *renderer->report()->gpu_parts;
    const float all = std::accumulate(parts.begin(), parts.end(), 0.0F);
    const std::chrono::duration<float, std::milli> passed =
        std::chrono::steady_clock::now() - start;
    CHECK(all < passed.count());
    CHECK(renderer->report()->prepare_time > 0.0F);
    CHECK(renderer->report()->prepare_time + renderer->report()->wait_time < passed.count());
    // Both cubes together, and again in each part of the shadows that they reach.
    const std::uint32_t with_shadows = renderer->report()->draw_calls;
    CHECK(with_shadows >= 2);
    CHECK(renderer->report()->triangles == with_shadows * 24);

    // The sky and the clouds are kept while nothing moves.
    render(3);
    CHECK(renderer->report()->frame == 4);
    CHECK(part(ray::GpuPart::Sky) == 0.0F);
    CHECK(part(ray::GpuPart::Clouds) == 0.0F);
    CHECK(part(ray::GpuPart::Shadows) > 0.0F);

    lights[0].shadows = false;
    render(3);
    CHECK(part(ray::GpuPart::Shadows) == 0.0F);
    CHECK(renderer->report()->draw_calls == 1);
    CHECK(renderer->report()->triangles == 24);
    check_no_validation_messages(*renderer);
}

TEST_CASE("The sky is painted again only when the camera gets much higher") {
    const auto renderer = make_renderer();
    std::array<ray::Light, 1> lights;
    lights[0].direction = normalise(Vec3{-0.3F, -0.8F, -0.4F});
    ray::FrameInput input;
    input.extent = {160, 120};
    auto& lighting = input.lighting.emplace();
    lighting.lights = lights;
    lighting.sky.emplace().sun = 0;
    lighting.sky->clouds.emplace();
    // Which parts were painted for a camera at this height that looks this way.
    const auto paints = [&](float height, float angle) {
        const Vec3 eye{5.0F * std::sin(angle), height, 5.0F * std::cos(angle)};
        input.view_projection = perspective(radians(60.0F), 4.0F / 3.0F, 0.1F) *
                                look_at(eye, {0, height, 0}, {0, 1, 0});
        REQUIRE(renderer->render(input).ok());
        const std::uint64_t frame = renderer->stats().frames_rendered;
        while (!renderer->report() || renderer->report()->frame < frame) {
            REQUIRE(renderer->render(input).ok());
        }
        const auto& parts = renderer->report()->gpu_parts.value();
        return std::pair{parts[static_cast<std::size_t>(ray::GpuPart::Sky)] > 0.0F,
                         parts[static_cast<std::size_t>(ray::GpuPart::Clouds)] > 0.0F};
    };
    using Painted = std::pair<bool, bool>;
    CHECK(paints(2.0F, 0.0F) == Painted{true, true});
    for (int i = 1; i < 8; ++i) { // Turning, and climbing a hill.
        CHECK(paints(2.0F + static_cast<float>(i), static_cast<float>(i) * 0.7F) ==
              Painted{false, true});
    }
    CHECK(paints(3000.0F, 0.0F) == Painted{true, true});
    CHECK(paints(3000.0F, 1.0F) == Painted{false, true});
    // Many small steps are a large one in the end.
    int painted = 0;
    for (int i = 1; i <= 20; ++i) {
        painted += paints(3000.0F + 15.0F * static_cast<float>(i), 1.0F).first ? 1 : 0;
    }
    CHECK(painted >= 3);
    CHECK(painted <= 11);
    check_no_validation_messages(*renderer);
}

TEST_CASE("Many pictures in a frame are drawn, although not all are measured") {
    const auto renderer = make_renderer();
    const auto cube = renderer->create_mesh(geometry::make_cube()).value();
    const std::array draws{ray::DrawItem{cube, {}}};
    const auto target = renderer->create_render_texture({32, 32}).value();
    std::vector<ray::OffscreenView> views(40);
    for (ray::OffscreenView& view : views) {
        view.target = target;
        view.draws = draws;
    }
    ray::FrameInput input;
    input.extent = {32, 32};
    input.offscreen_views = views;
    for (int i = 0; i < 3; ++i) {
        REQUIRE(renderer->render(input).ok());
    }
    CHECK(renderer->report()->draw_calls == 40);
    CHECK(renderer->report()->gpu_parts.has_value());
    check_no_validation_messages(*renderer);
}

TEST_CASE("The memory in use grows with textures, and shrinks again") {
    const auto renderer = make_renderer();
    ray::FrameInput input;
    input.extent = {32, 32};
    for (int i = 0; i < 3; ++i) { // Each frame in flight has buffers of its own.
        REQUIRE(renderer->render(input).ok());
    }
    const std::uint64_t before = renderer->stats().memory_bytes;
    CHECK(before > 0);
    const auto texture = renderer->create_render_texture({1024, 1024}).value();
    // Colour and depth, with four bytes per pixel each.
    CHECK(renderer->stats().memory_bytes >= before + 8 * 1024 * 1024);
    REQUIRE(renderer->destroy_texture(texture).ok());
    for (int i = 0; i < 3; ++i) {
        REQUIRE(renderer->render(input).ok());
    }
    CHECK(renderer->stats().memory_bytes == before);
}
