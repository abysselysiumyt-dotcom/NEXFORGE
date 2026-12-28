// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"

#include <array>
#include <cmath>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

constexpr Vec3 red{1.0F, 0.0F, 0.0F};
constexpr Vec3 green{0.0F, 1.0F, 0.0F};

ray::DrawItem unlit(ray::MeshHandle mesh, Mat4 transform, Vec3 colour) {
    return {mesh, transform, colour, false};
}

Image capture(ray::Renderer& renderer, const Mat4& view_projection,
              std::span<const ray::DrawItem> draws, ray::Extent extent = {200, 200}) {
    auto image = renderer.render_and_capture({extent, {}, view_projection, draws});
    if (!image) {
        FAIL(image.error().describe());
    }
    REQUIRE(image.value().has_value());
    return std::move(*image.value());
}

std::size_t count_drawn(const Image& image) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        count += (image.pixels[i] | image.pixels[i + 1] | image.pixels[i + 2]) != 0 ? 1U : 0U;
    }
    return count;
}

} // namespace

TEST_CASE("A cube appears at the size that the projection predicts") {
    const auto renderer = make_renderer();
    const auto cube = renderer->create_mesh(geometry::make_cube(1.0F));
    REQUIRE(cube.ok());
    // The front face is 2 m away. The view there is 2 * 2 * tan(45 / 2) = 1.657 m
    // high, so 200 pixels show the 1 m face as 120.7 pixels.
    const scene::OrbitCamera camera({}, 2.5F, 0.0F, 0.0F);
    const std::array draws{unlit(cube.value(), {}, red)};
    const Image image = capture(*renderer, camera.view_projection(1.0F), draws);
    const double side = std::sqrt(static_cast<double>(count_drawn(image)));
    CHECK(side == doctest::Approx(120.7).epsilon(0.01));
    CHECK(image.at(100, 100)[0] == 255);
    CHECK(image.at(100, 35)[0] == 0);
    CHECK(image.at(100, 45)[0] == 255);
    check_no_validation_messages(*renderer);
}

TEST_CASE("Nearer objects hide farther ones, whatever the drawing order") {
    const auto renderer = make_renderer();
    const auto cube = renderer->create_mesh(geometry::make_cube(1.0F)).value();
    const auto near_cube = unlit(cube, translation({0.0F, 0.0F, 1.0F}), red);
    const auto far_cube = unlit(cube, scaling({2.0F, 2.0F, 0.1F}), green);
    const Mat4 camera = scene::OrbitCamera({}, 6.0F, 0.0F, 0.0F).view_projection(1.0F);

    const Image near_first = capture(*renderer, camera, std::array{near_cube, far_cube});
    const Image far_first = capture(*renderer, camera, std::array{far_cube, near_cube});
    CHECK(near_first.at(100, 100) == std::array<std::uint8_t, 4>{255, 0, 0, 255});
    CHECK(near_first.at(100, 70) == std::array<std::uint8_t, 4>{0, 255, 0, 255});
    CHECK(near_first.pixels == far_first.pixels);
    check_no_validation_messages(*renderer);
}

TEST_CASE("Only outsides are drawn, also for mirrored objects") {
    const auto renderer = make_renderer();
    const auto plane = renderer->create_mesh(geometry::make_plane()).value();
    const Mat4 above = scene::OrbitCamera({}, 3.0F, 0.0F, 1.0F).view_projection(1.0F);
    const Mat4 below = scene::OrbitCamera({}, 3.0F, 0.0F, -1.0F).view_projection(1.0F);
    const std::array normal{unlit(plane, {}, red)};
    const std::array mirrored{unlit(plane, scaling({-1.0F, 1.0F, 1.0F}), red)};
    CHECK(count_drawn(capture(*renderer, above, normal)) > 1000);
    CHECK(count_drawn(capture(*renderer, below, normal)) == 0);
    CHECK(count_drawn(capture(*renderer, above, mirrored)) > 1000);
    CHECK(count_drawn(capture(*renderer, below, mirrored)) == 0);
}

TEST_CASE("Lit surfaces are brighter when they face the light") {
    const auto renderer = make_renderer();
    const auto sphere = renderer->create_mesh(geometry::make_sphere(1.0F)).value();
    const Mat4 camera = scene::OrbitCamera({}, 4.0F, 0.0F, 0.0F).view_projection(1.0F);
    ray::DrawItem item;
    item.mesh = sphere;
    const Image image = capture(*renderer, camera, std::array{item});
    CHECK(image.at(110, 60)[0] > image.at(110, 140)[0] + 50);

    // Turning or mirroring a sphere must not turn its light.
    item.transform = rotation({1.0F, 0.0F, 0.3F}, 2.0F) * scaling({-1.0F, 1.0F, 1.0F});
    const Image turned = capture(*renderer, camera, std::array{item});
    for (const std::uint32_t row : {60U, 100U, 140U}) {
        CHECK(std::abs(int{turned.at(100, row)[0]} - int{image.at(100, row)[0]}) <= 3);
    }
}

TEST_CASE("Destroyed meshes are refused") {
    const auto renderer = make_renderer();
    const auto mesh = renderer->create_mesh(geometry::make_cube()).value();
    const std::array draws{unlit(mesh, {}, red)};
    CHECK(renderer->stats().meshes == 1);
    REQUIRE(renderer->render({{64, 64}, {}, {}, draws}).ok());
    REQUIRE(renderer->destroy_mesh(mesh).ok());
    CHECK(renderer->stats().meshes == 0);

    const auto outcome = renderer->render({{64, 64}, {}, {}, draws});
    REQUIRE_FALSE(outcome.ok());
    CHECK(outcome.error().code == ErrorCode::NotFound);
    CHECK(renderer->stats().frames_rendered == 1);
    CHECK(renderer->destroy_mesh(mesh).error().code == ErrorCode::NotFound);
    CHECK(renderer->render({{64, 64}, {}, {}, {}}).ok());
    check_no_validation_messages(*renderer);
}

TEST_CASE("A mesh destroyed right after drawing outlives the frame that uses it") {
    const auto renderer = make_renderer();
    const Mat4 camera = scene::OrbitCamera({}, 4.0F, 0.0F, 0.0F).view_projection(1.0F);
    // Created up front, because uploading waits for the GPU and would hide a mistake.
    std::array<ray::MeshHandle, 10> meshes;
    for (auto& mesh : meshes) {
        mesh = renderer->create_mesh(geometry::make_sphere(1.0F, 64, 32)).value();
    }
    // Validation reports an error if a buffer is freed while a frame uses it.
    for (const auto mesh : meshes) {
        const std::array draws{unlit(mesh, {}, red)};
        REQUIRE(renderer->render({{256, 256}, {}, camera, draws}).ok());
        REQUIRE(renderer->destroy_mesh(mesh).ok());
    }
    check_no_validation_messages(*renderer);
}

TEST_CASE("Broken meshes are refused and rendering continues") {
    const auto renderer = make_renderer();
    geometry::MeshData mesh = geometry::make_cube();
    mesh.indices.back() = 1000;
    const auto created = renderer->create_mesh(mesh);
    REQUIRE_FALSE(created.ok());
    CHECK(created.error().code == ErrorCode::InvalidArgument);
    CHECK(renderer->render({{32, 32}, {}, {}, {}}).ok());
    check_no_validation_messages(*renderer);
}
