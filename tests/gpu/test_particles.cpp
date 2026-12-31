// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <algorithm>
#include <vector>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

constexpr ray::Extent extent{200, 200};

struct Stage {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::FrameInput input;
    std::vector<ray::ParticleEmitter> emitters;
    std::vector<ray::DrawItem> draws;

    Stage() {
        input.extent = extent;
        input.view_projection =
            perspective(radians(60.0F), 1.0F, 0.1F) * look_at({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
        input.lighting.emplace();
    }
    Image capture() {
        input.particles = emitters;
        input.draws = draws;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return *std::move(image).value();
    }
};

/// One that stays where it is, in the middle of its life.
ray::ParticleEmitter still(ray::ParticleLook look = ray::ParticleLook::Glow) {
    ray::ParticleEmitter e;
    e.look = look;
    e.burst = 1;
    e.repeat = false;
    e.lifetime = 2.0F;
    e.time = 1.0;
    e.speed = 0.0F;
    e.size_start = e.size_end = 1.0F;
    e.glow = 1.0F;
    return e;
}

struct Seen {
    std::size_t count = 0;
    float x = 0.0F; ///< Their middle.
    float y = 0.0F;
};
Seen bright(const Image& image, int limit = 40) {
    Seen seen;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const auto p = image.at(x, y);
            if (std::max({p[0], p[1], p[2]}) > limit) {
                ++seen.count;
                seen.x += static_cast<float>(x);
                seen.y += static_cast<float>(y);
            }
        }
    }
    if (seen.count > 0) {
        seen.x /= static_cast<float>(seen.count);
        seen.y /= static_cast<float>(seen.count);
    }
    return seen;
}

} // namespace

TEST_CASE("Every look of a particle is drawn where it is, and in its colour") {
    Stage stage;
    CHECK(bright(stage.capture()).count == 0);
    for (const auto look :
         {ray::ParticleLook::Glow, ray::ParticleLook::Smoke, ray::ParticleLook::Flame,
          ray::ParticleLook::Spark, ray::ParticleLook::Drop}) {
        CAPTURE(static_cast<int>(look));
        ray::ParticleEmitter e = still(look);
        e.transform = translation({1, 0, 0});
        e.colour_start = e.colour_middle = e.colour_end = {1.0F, 0.1F, 0.1F};
        stage.emitters = {e};
        const Image image = stage.capture();
        const Seen seen = bright(image);
        CHECK(seen.count > 60);
        CHECK(std::abs(seen.x - 134.6F) < 8.0F); // 1 m at a distance of 5 m.
        CHECK(std::abs(seen.y - 100.0F) < 8.0F);
        const auto middle = image.at(134, 100);
        CHECK(middle[0] > middle[1]);
    }
    CHECK(stage.renderer->report().has_value());
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Particles fly, fall and land, and the same time gives the same picture") {
    Stage stage;
    ray::ParticleEmitter e = still();
    e.size_start = e.size_end = 0.4F;
    e.speed = 1.5F; // Straight up.
    stage.emitters = {e};
    const Image up = stage.capture();
    CHECK(bright(up).y < 60.0F);
    stage.emitters[0].speed = 0.0F;
    stage.emitters[0].gravity = 2.0F;
    CHECK(bright(stage.capture()).y > 125.0F);
    stage.emitters[0].ground = true;
    const Seen landed = bright(stage.capture());
    CHECK(landed.y > 85.0F);
    CHECK(landed.y < 100.0F);
    stage.emitters[0] = e;
    CHECK(stage.capture().pixels == up.pixels);
    // Before it was born and after its death there is nothing.
    for (const double time : {-0.1, 2.1}) {
        stage.emitters[0].time = time;
        CHECK(bright(stage.capture(), 1).count == 0);
    }
}

TEST_CASE("Things in front hide particles, and smoke hides what is behind it") {
    Stage stage;
    const auto cube = stage.renderer->create_mesh(geometry::make_cube()).value();
    ray::DrawItem wall{cube, translation({0, 0, 2}) * scaling({3, 3, 0.1F}), {0, 0, 0}, false};
    stage.emitters = {still()};
    stage.draws = {wall};
    CHECK(bright(stage.capture(), 5).count == 0);

    // A white wall behind.
    stage.draws[0].transform = translation({0, 0, -2}) * scaling({20, 20, 0.1F});
    stage.draws[0].colour = {0.7F, 0.7F, 0.7F};
    stage.emitters.clear();
    const int clear = stage.capture().at(100, 100)[0];
    ray::ParticleEmitter dark = still();
    dark.colour_start = dark.colour_middle = dark.colour_end = {0, 0, 0};
    dark.opacity = 0.9F;
    stage.emitters = {dark};
    CHECK(stage.capture().at(100, 100)[0] < clear / 2);
    stage.emitters[0].additive = 1.0F; // Adding no light changes nothing.
    CHECK(stage.capture().at(100, 100)[0] == clear);
}

TEST_CASE("Unseen emitters cost nothing, and particles are counted") {
    Stage stage;
    ray::ParticleEmitter e = still();
    e.burst = 50;
    stage.emitters = {e, e};
    stage.emitters[1].transform = translation({0, 0, 30}); // Behind the camera.
    for (int i = 0; i < 3; ++i) {
        (void)stage.capture();
    }
    REQUIRE(stage.renderer->report().has_value());
    CHECK(stage.renderer->report()->draw_calls == 1);
    CHECK(stage.renderer->report()->triangles == 100);
    REQUIRE(stage.renderer->report()->gpu_parts.has_value());
    CHECK(stage.renderer->report()->gpu_parts->at(
              static_cast<std::size_t>(ray::GpuPart::Particles)) > 0.0F);
}

TEST_CASE("Every ready-made effect shows something, and moves") {
    const auto renderer = make_renderer();
    auto scenes = SceneRenderer::create(*renderer);
    REQUIRE(scenes.ok());
    const auto picture = [&](const scene::Scene& scene, double time) {
        const auto collected = scenes.value()->collect(scene, 0.0F, time);
        ray::FrameInput input;
        input.extent = extent;
        input.view_projection =
            perspective(radians(60.0F), 1.0F, 0.1F) * look_at({0, 2, 8}, {0, 1.5F, 0}, {0, 1, 0});
        input.draws = collected.draws;
        input.lighting = collected.lighting;
        input.particles = collected.particles;
        auto image = renderer->render_and_capture(input);
        REQUIRE(image.ok());
        return *std::move(image).value();
    };
    for (const scene::Effect effect : scene::all_effects) {
        CAPTURE(scene::name_of(effect));
        scene::Scene scene;
        scene::add_effect(scene, effect, {});
        const bool once = effect == scene::Effect::Explosion;
        const Image first = picture(scene, once ? 0.3 : 3.0);
        CHECK(bright(first, 25).count > 30);
        CHECK(first.pixels != picture(scene, once ? 0.4 : 3.1).pixels);
    }
    check_no_validation_messages(*renderer);
}

TEST_CASE("Particles show a picture, and a sheet of them one after the other") {
    Stage stage;
    // Four parts: red, green, blue, and one that cannot be seen.
    Image sheet{64, 64, {}};
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            const std::uint32_t part = (x < 32 ? 0U : 1U) + (y < 32 ? 0U : 2U);
            for (std::uint32_t channel = 0; channel < 3; ++channel) {
                sheet.pixels.push_back(part == channel ? 255 : 0);
            }
            sheet.pixels.push_back(part == 3 ? 0 : 255);
        }
    }
    const auto texture = stage.renderer->create_texture(sheet, {.srgb = true, .mipmaps = true});
    REQUIRE(texture.ok());
    ray::ParticleEmitter e = still(ray::ParticleLook::Picture);
    e.picture = texture.value();
    stage.emitters = {e};
    const auto strongest = [](std::array<std::uint8_t, 4> p) {
        return static_cast<int>(std::max_element(p.begin(), p.begin() + 3) - p.begin());
    };
    // As a whole, the right way round.
    const Image whole = stage.capture();
    CHECK(strongest(whole.at(92, 92)) == 0);
    CHECK(strongest(whole.at(108, 92)) == 1);
    CHECK(strongest(whole.at(92, 108)) == 2);
    CHECK(whole.at(85, 85)[0] > 100); // Up to the corners, unlike the round ones.
    CHECK(bright(whole).count > 500);

    stage.emitters[0].columns = 2;
    stage.emitters[0].rows = 2;
    for (int part = 0; part < 3; ++part) {
        CAPTURE(part);
        stage.emitters[0].time = 2.0 * (0.25 * part + 0.04);
        const Image image = stage.capture();
        for (const auto& [x, y] : {std::pair{90U, 90U}, {110U, 90U}, {90U, 110U}, {110U, 110U}}) {
            CHECK(strongest(image.at(x, y)) == part);
        }
    }

    // Turned, it reaches farther out, and the corners of the upright one are empty.
    stage.emitters[0] = e;
    stage.emitters[0].spin = 1.0F;
    CHECK(stage.capture().pixels != whole.pixels);

    // Without the picture, a glow takes its place.
    REQUIRE(stage.renderer->destroy_texture(texture.value()).ok());
    stage.emitters = {e};
    const Image glow = stage.capture();
    CHECK(bright(glow).count > 60);
    CHECK(bright(glow).count < bright(whole).count);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Emitters that are switched off are not drawn") {
    const auto renderer = make_renderer();
    auto scenes = SceneRenderer::create(*renderer);
    REQUIRE(scenes.ok());
    scene::Scene scene;
    const scene::Entity fire = scene::add_effect(scene, scene::Effect::Fire, {});
    CHECK(scenes.value()->collect(scene, 0.0F, 1.0).particles.size() == 3);
    const scene::Entity first = scene::emitters_in(scene, fire).front();
    scene::Components components = scene.components(first);
    components.particles->enabled = false;
    REQUIRE(scene.set_components(first, components).ok());
    CHECK(scenes.value()->collect(scene, 0.0F, 1.0).particles.size() == 2);
}
