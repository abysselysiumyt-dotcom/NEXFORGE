// SPDX-License-Identifier: Apache-2.0
//
// Materials that bring their own code.
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"

#include <array>
#include <ostream>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

/// A square that fills the picture and faces the camera.
struct Board {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::DrawItem item;
    Mat4 camera = scene::OrbitCamera({}, 2.2F, 0.0F, radians(89.9F)).view_projection(1.0F);
    float time = 0.0F;

    Board() {
        item.mesh = renderer->create_mesh(geometry::make_plane(2.0F, 2.0F)).value();
        item.lit = false; // Shows the colours as they are.
    }
    ray::MaterialHandle use(std::string_view code, std::span<const Vec4> values = {},
                            std::span<const ray::TextureHandle> pictures = {}, bool holes = false) {
        const auto shader = renderer->create_shader(code, holes);
        if (!shader) {
            FAIL(shader.error().describe());
        }
        item.material = renderer->create_material({shader.value(), pictures, values}).value();
        item.surface.alpha_cutoff = holes ? 0.5F : 0.0F;
        return item.material;
    }
    Image capture(std::span<const ray::DrawItem> items) {
        ray::FrameInput input{{64, 64}, {}, camera, items};
        input.time = time;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
    Image capture() { return capture({&item, 1}); }
};

Vec3 colour_at(const Image& image, std::uint32_t x, std::uint32_t y) {
    const auto pixel = image.at(x, y);
    return linear_from_srgb({static_cast<float>(pixel[0]) / 255.0F,
                             static_cast<float>(pixel[1]) / 255.0F,
                             static_cast<float>(pixel[2]) / 255.0F});
}
bool near(Vec3 a, Vec3 b) { return length(a - b) < 0.02F; }

} // namespace

TEST_CASE("A material shows the numbers that it gets, also when they change") {
    Board board;
    const std::array<Vec4, 2> first{{{0.5F, 0.0F, 0.0F, 0.0F}, {0.0F, 0.25F, 0.0F, 0.0F}}};
    const auto material = board.use("void material(inout Surface surface) {\n"
                                    "    surface.colour = value(0).rgb + value(1).rgb;\n"
                                    "}\n",
                                    first);
    CHECK(near(colour_at(board.capture(), 32, 32), {0.5F, 0.25F, 0.0F}));
    const std::array<Vec4, 2> second{{{0.0F, 0.0F, 0.5F, 0.0F}, {0.1F, 0.0F, 0.0F, 0.0F}}};
    REQUIRE(board.renderer->set_values(material, second));
    CHECK(near(colour_at(board.capture(), 32, 32), {0.1F, 0.0F, 0.5F}));
    CHECK_FALSE(board.renderer->set_values(material, {second.data(), 1}));

    // Another material with the same code keeps numbers of its own.
    ray::DrawItem other = board.item;
    other.transform = translation({1.0F, 0.1F, 0.0F});
    const auto shader = board.renderer->create_shader(
        "void material(inout Surface surface) { surface.colour = value(1).rgb; }", false);
    REQUIRE(shader);
    other.material = board.renderer->create_material({shader.value(), {}, first}).value();
    const std::array items{board.item, other};
    const Image both = board.capture(items);
    CHECK(near(colour_at(both, 10, 32), {0.1F, 0.0F, 0.5F}));
    CHECK(near(colour_at(both, 54, 32), {0.0F, 0.25F, 0.0F}));
    check_no_validation_messages(*board.renderer);
}

TEST_CASE("A material uses its pictures, the place and the time") {
    Board board;
    // Left red, right green.
    const Image picture{2, 1, {255, 0, 0, 255, 0, 255, 0, 255}};
    const auto texture = board.renderer->create_texture(picture, {.smooth = false}).value();
    board.use("void material(inout Surface surface) {\n"
              "    surface.colour = texture(picture_0, surface_uv()).rgb * texture(picture_7, "
              "surface_uv()).r;\n"
              "    surface.colour.b = seconds();\n"
              "}\n",
              {}, {&texture, 1});
    board.time = 0.25F;
    const Image image = board.capture();
    CHECK(near(colour_at(image, 16, 32), {1.0F, 0.0F, 0.25F}));
    CHECK(near(colour_at(image, 48, 32), {0.0F, 1.0F, 0.25F}));
    // It cannot be taken away while the material needs it.
    CHECK_FALSE(board.renderer->destroy_texture(texture));
    check_no_validation_messages(*board.renderer);
}

TEST_CASE("Holes of a material are also in its shadow") {
    const auto renderer = make_renderer();
    const auto plane = renderer->create_mesh(geometry::make_plane(2.0F, 2.0F)).value();
    const auto code = "void material(inout Surface surface) {\n"
                      "    surface.opacity = surface_position().x < 0.0 ? 0.0 : 1.0;\n"
                      "}\n";
    const auto shader = renderer->create_shader(code, true);
    REQUIRE(shader);
    ray::DrawItem ground{plane, scaling({4.0F, 1.0F, 4.0F}), {1.0F, 1.0F, 1.0F}};
    ray::DrawItem roof{plane, translation({0.0F, 2.0F, 0.0F}), {1.0F, 1.0F, 1.0F}};
    roof.material = renderer->create_material({shader.value(), {}, {}}).value();
    roof.surface.alpha_cutoff = 0.5F;
    roof.surface.double_sided = true;
    ray::Light sun;
    sun.direction = {0.0F, -1.0F, 0.0F};
    sun.shadows = true;
    ray::Lighting lighting;
    lighting.lights = {&sun, 1};
    lighting.ambient_sky = lighting.ambient_ground = {};
    // From below the roof, so that the ground is seen on both sides.
    const Mat4 camera =
        perspective(radians(70.0F), 1.0F, 0.1F) * look_at({0.0F, 1.5F, 2.5F}, {}, {0, 1, 0});
    const std::array items{ground, roof};
    ray::FrameInput input{{96, 96}, {}, camera, items};
    input.lighting = lighting;
    const auto image = renderer->render_and_capture(input);
    REQUIRE(image);
    CHECK(colour_at(*image.value(), 36, 48).x > 0.5F);  // The sun comes through the hole.
    CHECK(colour_at(*image.value(), 60, 48).x < 0.05F); // And not through the rest.
    check_no_validation_messages(*renderer);
}

TEST_CASE("Code that is wrong gives an error and harms nothing") {
    Board board;
    const auto wrong =
        board.renderer->create_shader("void material(inout Surface s) { oops; }", false);
    REQUIRE_FALSE(wrong);
    CHECK(wrong.error().message.find("oops") != std::string::npos);
    CHECK_FALSE(board.renderer->create_shader("", false));

    const auto material =
        board.use("void material(inout Surface surface) { surface.colour = vec3(0.5); }");
    (void)board.capture();
    REQUIRE(board.renderer->destroy_material(material));
    CHECK_FALSE(board.renderer->set_values(material, {}));
    board.item.material = {};
    for (int i = 0; i < 4; ++i) { // Long enough for the GPU to be done with it.
        (void)board.capture();
    }
    check_no_validation_messages(*board.renderer);
}

TEST_CASE("A shader goes when no material needs it any more") {
    Board board;
    const auto shader = board.renderer->create_shader(
        "void material(inout Surface surface) { surface.colour = vec3(0.5); }", false);
    REQUIRE(shader);
    board.item.material = board.renderer->create_material({shader.value(), {}, {}}).value();
    (void)board.capture();
    CHECK_FALSE(board.renderer->destroy_shader(shader.value()));
    REQUIRE(board.renderer->destroy_material(board.item.material));
    CHECK(board.renderer->destroy_shader(shader.value()));
    CHECK_FALSE(board.renderer->destroy_shader(shader.value()));
    board.item.material = {};
    for (int i = 0; i < 4; ++i) {
        (void)board.capture();
    }
    check_no_validation_messages(*board.renderer);
}
