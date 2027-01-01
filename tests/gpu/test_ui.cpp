// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"

#include <array>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

/// A rectangle that shows one whole texture.
struct Rectangle {
    std::array<ray::UiVertex, 4> vertices;
    std::array<std::uint16_t, 6> indices{0, 1, 2, 0, 2, 3};
    std::array<ray::UiCommand, 1> commands;
    std::array<ray::UiDrawList, 1> lists;

    Rectangle(ray::TextureHandle texture, Vec2 min, Vec2 max, std::uint32_t colour = 0xFFFFFFFF)
        : vertices{{{min, {0, 0}, colour},
                    {{max.x, min.y}, {1, 0}, colour},
                    {max, {1, 1}, colour},
                    {{min.x, max.y}, {0, 1}, colour}}},
          commands{{{texture, {0, 0}, {10000, 10000}, 0, 6, 0}}},
          lists{{{vertices, indices, commands}}} {}
    Rectangle(const Rectangle&) = delete;
    Rectangle& operator=(const Rectangle&) = delete;

    [[nodiscard]] ray::UiDrawData data() const { return {lists}; }
};

using Pixel = std::array<std::uint8_t, 4>;

} // namespace

TEST_CASE("Interface pictures show their exact colours, in their place and clipped") {
    const auto renderer = make_renderer();
    // Top row red and mid grey, bottom row blue and white.
    const Image image{
        2, 2, {255, 0, 0, 255, 100, 100, 100, 255, 0, 0, 255, 255, 255, 255, 255, 255}};
    const auto texture = renderer->create_texture(image);
    REQUIRE(texture.ok());
    Rectangle rectangle(texture.value(), {10, 20}, {50, 60});
    rectangle.commands[0].clip_max = {45, 1000};
    const auto result = renderer->render_and_capture({{64, 64}, {}, {}, {}, {}, rectangle.data()});
    REQUIRE(result.ok());
    const Image& frame = *result.value();
    CHECK(frame.at(10, 20) == Pixel{255, 0, 0, 255});
    CHECK(frame.at(9, 20) == Pixel{0, 0, 0, 255});
    CHECK(frame.at(10, 19) == Pixel{0, 0, 0, 255});
    CHECK(frame.at(10, 59) == Pixel{0, 0, 255, 255});
    CHECK(frame.at(44, 20) == Pixel{100, 100, 100, 255});
    CHECK(frame.at(45, 20) == Pixel{0, 0, 0, 255});
    check_no_validation_messages(*renderer);
}

TEST_CASE("Interface colours are sRGB and blend with what is behind") {
    const auto renderer = make_renderer();
    const auto white = renderer->create_texture({1, 1, {255, 255, 255, 255}}).value();
    const Rectangle solid(white, {0, 0}, {32, 32}, 0xFF4080C0);
    const auto first = renderer->render_and_capture({{32, 32}, {}, {}, {}, {}, solid.data()});
    CHECK(first.value()->at(5, 5) == Pixel{0xC0, 0x80, 0x40, 255});
    const Rectangle half(white, {0, 0}, {32, 32}, 0x80FFFFFF);
    const auto second = renderer->render_and_capture({{32, 32}, {}, {}, {}, {}, half.data()});
    // Half of the light, which is 188 in sRGB.
    CHECK(std::abs(int{second.value()->at(5, 5)[0]} - 188) <= 1);
}

TEST_CASE("A view in a texture looks exactly like the same view drawn directly") {
    const auto renderer = make_renderer();
    const auto cube = renderer->create_mesh(geometry::make_cube()).value();
    const std::array draws{ray::DrawItem{cube, {}, {0.9F, 0.4F, 0.1F}, true}};
    const Mat4 camera = scene::OrbitCamera({}, 3.0F, 0.5F, 0.4F).view_projection(1.5F);
    const ray::Extent extent{150, 100};
    const ray::Colour background{0.1F, 0.2F, 0.3F, 1.0F};
    const auto direct = renderer->render_and_capture({extent, background, camera, draws});

    const auto texture = renderer->create_render_texture(extent).value();
    const std::array views{ray::OffscreenView{texture, background, camera, draws}};
    const Rectangle rectangle(texture, {0, 0}, {150, 100});
    for (int i = 0; i < 4; ++i) { // Several frames share the texture.
        REQUIRE(renderer->render({extent, {}, {}, {}, views, rectangle.data()}).ok());
    }
    const auto shown = renderer->render_and_capture({extent, {}, {}, {}, views, rectangle.data()});
    REQUIRE(shown.ok());
    CHECK(shown.value()->pixels == direct.value()->pixels);
    check_no_validation_messages(*renderer);
}

TEST_CASE("The ground grid shows on an empty ground and on a floor, but not through things") {
    const auto renderer = make_renderer();
    const auto plane = renderer->create_mesh(geometry::make_plane(20, 20)).value();
    const auto cube = renderer->create_mesh(geometry::make_cube(2)).value();
    const scene::OrbitCamera camera({0.5F, 0, 0.5F}, 6.0F, 0.0F, 1.2F);
    const ray::Extent extent{200, 200};
    const auto texture = renderer->create_render_texture(extent).value();
    const Rectangle rectangle(texture, {0, 0}, {200, 200});
    const auto picture = [&](std::span<const ray::DrawItem> draws, bool grid) {
        ray::OffscreenView view{texture, {}, camera.view_projection(1.0F), draws};
        if (grid) {
            view.grid_eye = camera.position();
        }
        const std::array views{view};
        return *renderer->render_and_capture({extent, {}, {}, {}, views, rectangle.data()}).value();
    };
    const auto changed = [](const Image& a, const Image& b) {
        std::size_t count = 0;
        for (std::size_t i = 0; i < a.pixels.size(); i += 4) {
            count += a.pixels[i] != b.pixels[i] || a.pixels[i + 2] != b.pixels[i + 2] ? 1U : 0U;
        }
        return count;
    };
    CHECK(changed(picture({}, false), picture({}, true)) > 1000);
    const std::array floor{ray::DrawItem{plane, {}, {0.2F, 0.2F, 0.2F}, false}};
    const Image with_floor = picture(floor, true);
    CHECK(changed(picture(floor, false), with_floor) > 1000);
    // The red axis runs through the picture without gaps, so the floor never wins.
    const Vec3 axis = transform_point(camera.view_projection(1.0F), {0.5F, 0, 0});
    const auto row = static_cast<std::uint32_t>((axis.y + 1.0F) * 100.0F);
    const float blue_axis =
        (transform_point(camera.view_projection(1.0F), {0, 0, 0}).x + 1.0F) * 100.0F;
    const auto is_red = [](const Pixel& p) { return p[0] > p[1] + 40 && p[0] > p[2] + 40; };
    for (std::uint32_t x = 5; x < 195; ++x) {
        if (std::abs(static_cast<float>(x) - blue_axis) > 3.0F) {
            CHECK((is_red(with_floor.at(x, row)) || is_red(with_floor.at(x, row - 1))));
        }
    }
    // A cube around the camera's target covers the grid there completely.
    const std::array box{
        ray::DrawItem{cube, translation({0.5F, 0, 0.5F}), {0.2F, 0.2F, 0.2F}, false}};
    CHECK(picture(box, true).at(100, 100) == picture(box, false).at(100, 100));
    check_no_validation_messages(*renderer);
}

TEST_CASE("Textures can be replaced while frames use them") {
    const auto renderer = make_renderer();
    for (int i = 0; i < 10; ++i) {
        const auto texture = renderer->create_render_texture({64, 64}).value();
        const std::array views{ray::OffscreenView{texture, {1, 0, 0, 1}, {}, {}}};
        const Rectangle rectangle(texture, {0, 0}, {64, 64});
        REQUIRE(renderer->render({{64, 64}, {}, {}, {}, views, rectangle.data()}).ok());
        REQUIRE(renderer->destroy_texture(texture).ok());
        REQUIRE(renderer->render({{64, 64}, {}, {}, {}}).ok());
    }
    CHECK(renderer->stats().textures == 0);
    check_no_validation_messages(*renderer);
}

TEST_CASE("Mistakes in interface data are errors, and rendering continues") {
    const auto renderer = make_renderer();
    const auto texture = renderer->create_texture({1, 1, {1, 2, 3, 255}}).value();
    CHECK_FALSE(renderer->create_texture({2, 2, {1, 2, 3}}).ok());
    CHECK_FALSE(renderer->create_render_texture({0, 5}).ok());

    // Cannot be drawn into, because it is not a render texture.
    const std::array views{ray::OffscreenView{texture, {}, {}, {}}};
    CHECK_FALSE(renderer->render({{32, 32}, {}, {}, {}, views}).ok());

    Rectangle rectangle(texture, {0, 0}, {32, 32});
    rectangle.commands[0].index_count = 9;
    CHECK_FALSE(renderer->render({{32, 32}, {}, {}, {}, {}, rectangle.data()}).ok());
    rectangle.commands[0].index_count = 6;
    CHECK(renderer->render({{32, 32}, {}, {}, {}, {}, rectangle.data()}).ok());
    REQUIRE(renderer->destroy_texture(texture).ok());
    // The interface may have been put together before, but only once.
    const auto last = renderer->render_and_capture({{32, 32}, {}, {}, {}, {}, rectangle.data()});
    REQUIRE(last);
    CHECK(last.value()->at(16, 16) == std::array<std::uint8_t, 4>{1, 2, 3, 255});
    CHECK_FALSE(renderer->render({{32, 32}, {}, {}, {}, {}, rectangle.data()}).ok());
    CHECK(renderer->render({{32, 32}, {}, {}, {}}).ok());
    check_no_validation_messages(*renderer);
}
