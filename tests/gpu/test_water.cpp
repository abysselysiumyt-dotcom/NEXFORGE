// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/sky.hpp"
#include "nexforge/scene/water.hpp"
#include "nexforge/scene_physics/scene_player.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <cmath>
#include <vector>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

constexpr ray::Extent extent{200, 200};

/// A white ground 2 m below a flat surface, seen from above.
struct Stage {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::MeshHandle cube = renderer->create_mesh(geometry::make_cube()).value();
    ray::FrameInput input;
    std::vector<ray::DrawItem> draws;
    std::vector<ray::Water> waters;

    Stage() {
        input.extent = extent;
        input.lighting.emplace().ambient_sky = {0.8F, 0.8F, 0.8F};
        look_from({0, 8, 0.01F});
        add({0, -2.5F, 0}, {40, 1, 40}, {1, 1, 1});
    }
    void look_from(Vec3 eye, Vec3 at = {}) {
        input.view_projection =
            perspective(radians(60.0F), 1.0F, 0.1F) * look_at(eye, at, {0, 1, 0});
    }
    void add(Vec3 place, Vec3 size, Vec3 colour) {
        draws.push_back({cube, translation(place) * scaling(size), colour});
    }
    Image capture() {
        input.draws = draws;
        input.waters = waters;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return *std::move(image).value();
    }
};

ray::Water flat_water() {
    ray::Water water;
    water.half_size = {2, 2};
    water.depth = 2.0F;
    water.colour = {0.0F, 0.1F, 0.4F};
    water.clarity = 2.0F;
    water.foam = 0.0F;
    water.light_net = 0.0F;
    for (std::size_t i = 0; i < water.waves.size(); ++i) {
        water.waves.at(i).turn = {1.0F + static_cast<float>(i), 0.5F};
    }
    return water;
}

int brightness(const std::uint8_t* p) { return p[0] + p[1] + p[2]; }

std::size_t different(const Image& a, const Image& b, int limit = 6) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        count += std::abs(int{a.pixels[i]} - int{b.pixels[i]}) > limit ? 1U : 0U;
    }
    return count;
}

} // namespace

TEST_CASE("Water colours what is in it, and nothing beside or above it") {
    Stage stage;
    stage.add({1, 1, 0}, {0.8F, 0.2F, 0.8F}, {1, 0, 0}); // Above the water.
    const Image without = stage.capture();
    stage.waters = {flat_water()};
    const Image with = stage.capture();
    // 2 m are 43 pixels to each side.
    CHECK(std::ranges::equal(with.at(10, 10), without.at(10, 10)));
    const auto ground = with.at(85, 100);
    CHECK(int{ground[2]} > ground[0] + 60); // Blue.
    CHECK(int{without.at(85, 100)[2]} < without.at(85, 100)[0] + 20);
    CHECK(std::ranges::equal(with.at(128, 100), without.at(128, 100)));

    // One sees less of the ground through murky water, and nearly all through clear water.
    stage.waters[0].clarity = 0.1F;
    const Image murky = stage.capture();
    CHECK(brightness(murky.at(85, 100).data()) < brightness(ground.data()));
    stage.waters[0].clarity = 500.0F;
    const Image clear = stage.capture();
    CHECK(std::abs(brightness(clear.at(85, 100).data()) - brightness(without.at(85, 100).data())) <
          60);
    // Shallow places are brighter than deep ones.
    stage.waters[0].clarity = 2.0F;
    stage.add({-1, -1, 0}, {1, 1.8F, 3}, {1, 1, 1});
    const Image shallow = stage.capture();
    CHECK(brightness(shallow.at(78, 100).data()) > brightness(shallow.at(100, 100).data()) + 40);

    REQUIRE(stage.renderer->report().has_value());
    REQUIRE(stage.renderer->report()->gpu_parts.has_value());
    CHECK(stage.renderer->report()->gpu_parts->at(static_cast<std::size_t>(ray::GpuPart::Water)) >
          0.0F);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("The surface is drawn where the engine says it is") {
    scene::WaterComponent settings;
    settings.wave_height = 1.2F;
    settings.wave_length = 7.0F;
    settings.wave_direction = 70.0F;
    scene::Waves waves = scene::waves_of(settings, 3.0F, 12.5);
    waves.pinch = 0.0F; // At its edge, water does not move to the side.

    Stage stage;
    stage.draws.clear();
    ray::Water water;
    water.half_size = {9, 0.05F};
    water.depth = 1.8F;
    water.pinch = 0.0F;
    water.wave_height = settings.wave_height;
    for (std::size_t i = 0; i < waves.waves.size(); ++i) {
        const scene::Wave& wave = waves.waves.at(i);
        water.waves.at(i) = {wave.turn, wave.height, wave.phase};
    }
    stage.waters = {water};
    // From the side, without perspective: 20 m wide and 4 m high.
    Mat4 side;
    side.at(0, 0) = 0.1F;
    side.at(1, 1) = -0.5F;
    side.at(2, 2) = 0.01F;
    side.at(2, 3) = 0.5F;
    stage.input.view_projection = side;
    const Image image = stage.capture();
    float highest = -10.0F;
    for (std::uint32_t x = 15; x < 185; x += 5) {
        std::uint32_t y = 0;
        while (y < 200 && brightness(image.at(x, y).data()) < 10) {
            ++y;
        }
        const float place = (static_cast<float>(x) + 0.5F) / 10.0F - 10.0F;
        const float drawn = 2.0F - static_cast<float>(y) / 50.0F;
        const float expected = std::max(scene::water_at(waves, {place, 0.05F}).height,
                                        scene::water_at(waves, {place, -0.05F}).height);
        CAPTURE(x);
        // Cells at the far ends are wider, so the smallest waves are missing there.
        CHECK(std::abs(drawn - expected) < 0.08F);
        highest = std::max(highest, drawn);
    }
    CHECK(highest > 0.2F);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Waves move with time, and the same moment looks the same") {
    auto renderer = make_renderer();
    auto scenes = std::move(SceneRenderer::create(*renderer)).value();
    scene::Scene scene;
    scene::add_sky(scene);
    scene::add_water(scene, scene::WaterKind::Sea, {});
    ray::FrameInput input;
    input.extent = extent;
    input.view_projection =
        perspective(radians(60.0F), 1.0F, 0.1F) * look_at({0, 3, 8}, {0, 2, 0}, {0, 1, 0});
    const auto at = [&](double time) {
        const auto picture = scenes->collect(scene, 0.0F, time);
        CHECK(picture.moves);
        input.draws = picture.draws;
        input.lighting = picture.lighting;
        input.waters = picture.waters;
        input.time = picture.time;
        return *std::move(renderer->render_and_capture(input)).value();
    };
    const Image first = at(1.0);
    const Image later = at(1.5);
    CHECK(different(first, later) > 2000);
    CHECK(at(1.0).pixels == first.pixels);
    // It reaches the horizon, which is a bit above the middle, and not the sky.
    const auto near = first.at(100, 180);
    CHECK(int{near[2]} > near[0] + 20);
    input.waters = {};
    const Image dry = *std::move(renderer->render_and_capture(input)).value();
    CHECK(different(first, dry) > 20000);
    CHECK(std::ranges::equal(dry.at(100, 20), first.at(100, 20)));
    check_no_validation_messages(*renderer);
}

TEST_CASE("In the water everything is in its colour, and its surface is seen from below") {
    Stage stage;
    stage.waters = {flat_water()};
    stage.waters[0].endless = true;
    stage.add({0, -1.5F, -3}, {1, 1, 1}, {1, 1, 1});
    stage.look_from({0, -1, 2}, {0, -1.2F, -3});
    const Image inside = stage.capture();
    const auto block = inside.at(100, 105);
    CHECK(int{block[2]} > block[0] + 40);
    // Just above the surface, looking away from it, there is no water.
    stage.look_from({0, 0.5F, 2}, {0, 3, 0});
    const Image above = stage.capture();
    stage.waters.clear();
    CHECK(different(above, stage.capture()) == 0);
    // Straight up from below one sees out.
    stage.waters = {flat_water()};
    stage.waters[0].clarity = 500.0F;
    stage.add({0, 5, 0}, {3, 0.1F, 3}, {1, 0, 0});
    stage.look_from({0, -1, 0.01F}, {0, 3, 0});
    const Image up = stage.capture();
    CHECK(int{up.at(100, 100)[0]} > up.at(100, 100)[1] + 30);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Water is drawn with smooth edges, with glass, and several at once") {
    Stage stage;
    const auto target = stage.renderer->create_render_texture(extent, true);
    REQUIRE(target.ok());
    ray::ShaderOptions options;
    options.behind = true;
    const auto shader = stage.renderer->create_shader(
        "#define BEHIND BEHIND_STRAIGHT\n#define BLEND_MODE BLEND_TRANSLUCENT\n"
        "vec3 material_offset() { return vec3(0.0); }\n"
        "void material(inout Surface s) { s.colour = vec3(1.0, 0.0, 0.0); s.opacity = 0.3; }\n",
        options);
    if (!shader) {
        FAIL(shader.error().describe());
    }
    const auto glass =
        stage.renderer->create_material(ray::ProgrammedMaterial{shader.value(), {}, {}});
    REQUIRE(glass.ok());
    stage.add({0.8F, 1, 0}, {0.6F, 0.1F, 0.6F}, {1, 1, 1});
    stage.draws.back().material = glass.value();
    ray::Water second = flat_water();
    second.centre = {-5, 0, 0};
    second.half_size = {1, 1};
    stage.waters = {flat_water(), second};
    const Image direct = stage.capture();
    // One sees the water through the glass.
    const auto seen = direct.at(122, 100);
    const auto beside = direct.at(85, 100);
    CHECK(int{seen[0]} > beside[0] + 20);
    CHECK(seen[2] > 60);

    std::vector<ray::OffscreenView> views(1);
    views[0].target = target.value();
    views[0].view_projection = stage.input.view_projection;
    views[0].draws = stage.draws;
    views[0].waters = stage.waters;
    views[0].lighting = stage.input.lighting;
    stage.input.offscreen_views = views;
    const ray::UiVertex corners[] = {{{0, 0}, {0, 0}, 0xFFFFFFFFU},
                                     {{200, 0}, {1, 0}, 0xFFFFFFFFU},
                                     {{200, 200}, {1, 1}, 0xFFFFFFFFU},
                                     {{0, 200}, {0, 1}, 0xFFFFFFFFU}};
    const std::uint16_t indices[] = {0, 1, 2, 0, 2, 3};
    const ray::UiCommand command{target.value(), {0, 0}, {200, 200}, 0, 6, 0};
    const ray::UiDrawList list{corners, indices, {&command, 1}};
    stage.input.ui.lists = {&list, 1};
    const Image shown = stage.capture();
    for (const std::uint32_t x : {85U, 122U, 10U}) {
        CAPTURE(x);
        CHECK(std::abs(brightness(shown.at(x, 100).data()) - brightness(direct.at(x, 100).data())) <
              12);
    }
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Ripples of things that fall into water are seen") {
    auto renderer = make_renderer();
    auto scenes = std::move(SceneRenderer::create(*renderer)).value();
    scene::Scene scene;
    scene::add_sky(scene); // So that there is something to mirror.
    scene::add_water(scene, scene::WaterKind::Pool, {});
    scene::Components ball;
    ball.shape = scene::ShapeComponent{scene::Shape::Sphere};
    ball.body = scene::BodyComponent{scene::BodyComponent::Type::Moving, 100.0F};
    const auto entity = scene.create("Ball");
    REQUIRE(scene.set_components(entity, ball).ok());
    REQUIRE(scene.set_local(entity, {{0, 3, 0}, {}, {0.8F, 0.8F, 0.8F}}).ok());
    auto player = std::move(ScenePlayer::create(scene, {})).value();
    for (int i = 0; i < 70; ++i) {
        player->step();
    }
    ray::FrameInput input;
    input.extent = extent;
    input.view_projection =
        perspective(radians(60.0F), 1.0F, 0.1F) * look_at({0, 6, 3}, {0, 1, 0}, {0, 1, 0});
    const auto shot = [&] {
        const auto picture = scenes->collect(player->scene(), 0.0F, player->time());
        input.draws = picture.draws;
        input.waters = picture.waters;
        input.lighting = picture.lighting;
        return *std::move(renderer->render_and_capture(input)).value();
    };
    scenes->ripples = player->ripples();
    REQUIRE(scenes->ripples.size() == 1);
    const Image with = shot();
    scenes->ripples.clear();
    CHECK(different(with, shot()) > 1000);
    check_no_validation_messages(*renderer);
}

TEST_CASE("Water is picked, but what lies just below its surface comes first") {
    scene::Scene scene;
    const auto lake = scene::add_water(scene, scene::WaterKind::Lake, {});
    const auto add = [&](Vec3 place) {
        scene::Components components;
        components.shape = scene::ShapeComponent{};
        const auto entity = scene.create("Cube");
        REQUIRE(scene.set_components(entity, components).ok());
        REQUIRE(scene.set_local(entity, {place, {}, {1, 1, 1}}).ok());
        return entity;
    };
    const auto shallow = add({0, -1.5F, 0});
    add({5, -10, 0});
    const ScenePicker picker;
    const auto down_at = [&](float x) {
        const auto hit = picker.pick(scene, {{x, 5, 0}, {0, -1, 0}});
        return hit ? hit->entity : scene::Entity{};
    };
    CHECK(down_at(0) == shallow);
    CHECK(down_at(5) == lake); // Too deep to be seen.
    CHECK(down_at(20) == lake);
    CHECK(down_at(40) == scene::Entity{});
    CHECK(picker.outline(scene, lake, {0, 5, 0}).size() == 12);
}
