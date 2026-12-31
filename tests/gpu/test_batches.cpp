// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"

#include <array>
#include <utility>
#include <vector>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

struct Scene {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::MeshHandle cube = renderer->create_mesh(geometry::make_cube()).value();
    ray::MeshHandle sphere = renderer->create_mesh(geometry::make_sphere()).value();
    ray::FrameInput input;
    std::array<ray::Light, 1> lights;
    std::vector<ray::DrawItem> drawn;

    Scene() {
        input.extent = {320, 240};
        input.view_projection = perspective(radians(60.0F), 4.0F / 3.0F, 0.1F) *
                                look_at({0, 2, 8}, {0, 0, 0}, {0, 1, 0});
        lights[0].direction = normalise(Vec3{-0.3F, -0.8F, -0.4F});
        input.lighting.emplace().lights = lights;
    }
    Image capture(std::vector<ray::DrawItem> draws) {
        drawn = std::move(draws);
        input.draws = drawn;
        input.lighting->lights = lights;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return *std::move(image).value();
    }
    /// About the picture that was captured last.
    std::uint32_t draw_calls() {
        const std::uint64_t frame = renderer->stats().frames_rendered;
        while (renderer->report().value_or(ray::FrameReport{}).frame < frame) {
            REQUIRE(renderer->render(input).ok());
        }
        return renderer->report()->draw_calls;
    }
};

} // namespace

TEST_CASE("Equal shapes are drawn together, each with its own place, colour and surface") {
    Scene scene;
    std::vector<ray::DrawItem> draws;
    for (int i = 0; i < 5; ++i) {
        const auto x = static_cast<float>(i) * 1.6F - 3.2F;
        const auto part = static_cast<float>(i) / 4.0F;
        draws.push_back({scene.cube, translation({x, 0, 0}), {part, 1.0F - part, 0.5F}});
        ray::DrawItem& ball = draws.emplace_back();
        ball.mesh = scene.sphere;
        ball.transform = translation({x, 1.5F, 0}) * scaling({0.6F, 0.6F, 0.6F});
        ball.lit = i % 2 == 0;
        ball.surface.metallic = part;
        ball.surface.roughness = 0.3F;
    }
    const Image together = scene.capture(draws);
    CHECK(scene.draw_calls() == 3); // Cubes, and spheres with and without light.

    // Drawn one by one on top of each other, they give the same picture.
    const auto background = scene.capture({}).pixels;
    std::vector<std::uint8_t> composed = background;
    for (const ray::DrawItem& draw : draws) {
        const auto alone = scene.capture({draw}).pixels;
        CHECK(scene.draw_calls() == 1);
        for (std::size_t i = 0; i < alone.size(); ++i) {
            if (alone[i] != background[i]) {
                composed[i] = alone[i];
            }
        }
    }
    CHECK(together.pixels == composed);
    check_no_validation_messages(*scene.renderer);
}

TEST_CASE("Mirrored and double-sided shapes get batches of their own") {
    Scene scene;
    const auto place = [](float x) { return translation({x, 0, 0}); };
    ray::DrawItem mirrored{scene.cube, place(2) * scaling({-1, 1, 1})};
    ray::DrawItem open{scene.cube, place(4)};
    open.surface.double_sided = true;
    const Image image =
        scene.capture({{scene.cube, place(0)}, mirrored, open, {scene.cube, place(-2)}});
    CHECK(scene.draw_calls() == 3);
    // All show their fronts. A cube seen from inside would look different.
    mirrored.transform = place(2);
    open.surface.double_sided = false;
    CHECK(image.pixels ==
          scene.capture({{scene.cube, place(0)}, mirrored, open, {scene.cube, place(-2)}}).pixels);
    CHECK(scene.draw_calls() == 1);
}

TEST_CASE("What is outside of the picture is not drawn, but its shadow is") {
    Scene scene;
    const std::vector<ray::DrawItem> behind{{scene.cube, translation({0, 2, 20})},
                                            {scene.sphere, translation({0, 2, 25})}};
    (void)scene.capture(behind);
    CHECK(scene.draw_calls() == 0);

    // The sun is behind the camera and low, so the tower throws its shadow into the picture.
    scene.lights[0].direction = normalise(Vec3{0, -0.35F, -1});
    scene.lights[0].shadows = true;
    const auto plane = scene.renderer->create_mesh(geometry::make_plane()).value();
    const ray::DrawItem ground{
        plane, translation({0, -1, 0}) * scaling({60, 1, 60}), {0.8F, 0.8F, 0.8F}};
    const ray::DrawItem tower{scene.cube, translation({0, 3, 12}) * scaling({2, 8, 2})};
    const Image without = scene.capture({ground});
    const Image with = scene.capture({ground, tower});
    CHECK(with.at(160, 180)[0] < without.at(160, 180)[0] - 40);
    CHECK(with.at(20, 200)[0] == without.at(20, 200)[0]);
    check_no_validation_messages(*scene.renderer);
}
