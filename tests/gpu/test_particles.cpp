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

ray::ParticleInput value(float number) { return {.a = {number, number, number}}; }
ray::ParticleInput value(Vec3 vector) { return {.a = vector, .together = false}; }
ray::ParticleInput between(Vec3 a, Vec3 b) {
    return {.mode = ray::ParticleInput::Mode::Random, .a = a, .b = b, .together = false};
}
ray::ParticleInput calculated(const char* formula, std::size_t components) {
    ray::ParticleInput input;
    input.mode = ray::ParticleInput::Mode::Formula;
    const auto steps = scene::compile_formula(formula, components);
    REQUIRE(steps.ok());
    for (const scene::FormulaStep& step : steps.value()) {
        input.formula.push_back({static_cast<float>(step.op), step.number});
    }
    return input;
}

using Op = ray::ParticleOp;
constexpr Vec3 white{1, 1, 1};

/// One that stays where it is, in the middle of its life.
ray::ParticleEmitter still(ray::ParticleLook look = ray::ParticleLook::Glow, float size = 1.0F,
                           Vec3 colour = white, float opacity = 1.0F) {
    ray::ParticleEmitter e;
    e.bursts = {{1, 0.0F}};
    e.repeat = false;
    e.time = 1.0;
    e.operations = {{Op::Initialize, 0, {value(2.0F), value(size), value(colour), value(opacity)}}};
    e.sprite = ray::ParticleSprite{.look = look, .glow = 1.0F};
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
        ray::ParticleEmitter e = still(look, 1.0F, {1.0F, 0.1F, 0.1F});
        e.transform = translation({1, 0, 0});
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
    ray::ParticleEmitter e = still(ray::ParticleLook::Glow, 0.4F);
    e.operations.push_back({Op::ConeVelocity, 0, {value(1.5F), value(0.0F)}}); // Straight up.
    stage.emitters = {e};
    const Image up = stage.capture();
    CHECK(bright(up).y < 60.0F);
    stage.emitters[0].operations[1] = {Op::Gravity, 0, {value(2.0F)}};
    CHECK(bright(stage.capture()).y > 125.0F);
    stage.emitters[0].operations.push_back(
        {Op::Collision, 1, {value(0.0F), value(0.0F), value(1.0F)}});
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
    stage.emitters = {still(ray::ParticleLook::Glow, 1.0F, {0, 0, 0}, 0.9F)};
    CHECK(stage.capture().at(100, 100)[0] < clear / 2);
    stage.emitters[0].sprite->additive = 1.0F; // Adding no light changes nothing.
    CHECK(stage.capture().at(100, 100)[0] == clear);
}

TEST_CASE("Unseen emitters cost nothing, and particles are counted") {
    Stage stage;
    ray::ParticleEmitter e = still();
    e.bursts[0].count = 50;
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
    e.sprite->picture = texture.value();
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

    stage.emitters[0].sprite->columns = 2;
    stage.emitters[0].sprite->rows = 2;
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
    stage.emitters[0].operations.push_back({Op::InitialRotation, 0, {value(30.0F)}});
    CHECK(stage.capture().pixels != whole.pixels);

    // Without the picture, a glow takes its place.
    REQUIRE(stage.renderer->destroy_texture(texture.value()).ok());
    stage.emitters = {e};
    const Image glow = stage.capture();
    CHECK(bright(glow).count > 60);
    CHECK(bright(glow).count < bright(whole).count);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Every kind of module does what it says") {
    Stage stage;
    const auto seen_with = [&](std::vector<ray::ParticleOperation> operations, double time = 1.0,
                               std::uint32_t count = 1, float size = 0.3F) {
        ray::ParticleEmitter e = still(ray::ParticleLook::Glow, size);
        e.bursts[0].count = count;
        e.time = time;
        e.operations.insert(e.operations.end(), operations.begin(), operations.end());
        stage.emitters = {e};
        return bright(stage.capture());
    };
    // A metre is 34.6 pixels.
    const auto near = [](float a, float b) { return std::abs(a - b) < 6.0F; };
    CHECK(near(seen_with({}).x, 99.5F));
    CHECK(near(seen_with({{Op::AddVelocity, 0, {value({1, 0, 0})}}}).x, 134.1F));
    CHECK(near(seen_with({{Op::Acceleration, 0, {value({2, 0, 0})}}}).x, 134.1F));
    CHECK(near(seen_with({{Op::Wind, 0, {value({1, 0, 0}), value(50.0F)}}}).x, 134.0F));
    // After 1 s with a drag of 1, it got 1 - 1/e of the way.
    CHECK(
        near(seen_with({{Op::AddVelocity, 0, {value({1, 0, 0})}}, {Op::Drag, 0, {value(1.0F)}}}).x,
             121.4F));
    CHECK(near(
        seen_with({{Op::AddVelocity, 0, {value({10, 0, 0})}}, {Op::SpeedLimit, 0, {value(1.0F)}}})
            .x,
        134.1F));
    CHECK(seen_with({{Op::PointAttraction, 0, {value(2.0F), value(0.0F), value({0, 5, 0})}}}).y <
          75.0F);
    // Too far away to be pulled.
    CHECK(
        near(seen_with({{Op::PointAttraction, 0, {value(2.0F), value(1.0F), value({0, 5, 0})}}}).y,
             99.5F));
    CHECK(near(
        seen_with({{Op::AddVelocity, 0, {value({1, 0, 0})}}, {Op::Orbit, 0, {value(180.0F)}}}).x,
        65.0F));
    CHECK(seen_with({{Op::CurlNoise, 0, {value(20.0F), value(0.5F), value(0.0F)}}}, 1.0, 1).count !=
          0);

    // Larger areas show more.
    const std::size_t one = seen_with({}).count;
    for (const ray::ParticleOperation& place :
         {ray::ParticleOperation{Op::BoxLocation, 0, {value({2, 2, 2})}},
          ray::ParticleOperation{Op::SphereLocation, 0, {value(1.0F)}},
          ray::ParticleOperation{Op::SphereLocation, 1, {value(1.0F)}},
          ray::ParticleOperation{Op::RingLocation, 0, {value(1.0F), value(0.1F)}},
          ray::ParticleOperation{Op::CylinderLocation, 1, {value(1.0F), value(1.0F)}}}) {
        CAPTURE(static_cast<int>(place.op));
        CHECK(seen_with({place}, 1.0, 40).count > one * 3);
    }
    // From the middle of a ball to all sides.
    CHECK(seen_with({{Op::SphereLocation, 0, {value(0.1F)}},
                     {Op::PointVelocity, 0, {value(1.0F), value({0, 0, 0})}}},
                    1.0, 60)
              .count > one * 4);

    // It bounces back up, sticks, or is gone.
    const ray::ParticleOperation fall{Op::Gravity, 0, {value(9.8F)}};
    const auto hit = [&](std::uint32_t choice, double time) {
        return seen_with({fall, {Op::Collision, choice, {value(-1.0F), value(0.9F), value(0.0F)}}},
                         time);
    };
    CHECK(hit(1, 1.5).y > 120.0F);
    CHECK(hit(0, 0.85).y < hit(1, 0.85).y - 12.0F); // Up again after 0.45 s.
    CHECK(hit(2, 0.3).count > 0);
    CHECK(hit(2, 0.8).count == 0);
    const ray::ParticleOperation fly{Op::AddVelocity, 0, {value({1, 0, 0})}};
    CHECK(seen_with({fly, {Op::KillVolume, 0, {value({1, 1, 1})}}}, 0.3).count > 0);
    CHECK(seen_with({fly, {Op::KillVolume, 0, {value({1, 1, 1})}}}, 0.9).count == 0);

    CHECK(seen_with({{Op::SizeOverLife, 0, {value(3.0F)}}}).count > one * 4);
    CHECK(seen_with({{Op::OpacityOverLife, 0, {value(0.0F)}}}).count == 0);
    CHECK(seen_with({{Op::SetValue, 3, {value(1.0F)}}}).count > one * 4);
    CHECK(near(seen_with({{Op::SetValue, 0, {value({-1, 0, 0})}}}).x, 65.0F));
    // Fast ones are three times as large.
    const ray::ParticleOperation by_speed{
        Op::SizeBySpeed, 0, {value(1.0F), value(3.0F), value(0.0F), value(1.0F)}};
    CHECK(seen_with({fly, by_speed}).count > seen_with({by_speed}).count * 4);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Values can be random, follow a curve, or be calculated") {
    Stage stage;
    const auto at = [&](ray::ParticleInput place, double time, std::uint32_t count = 1) {
        ray::ParticleEmitter e = still(ray::ParticleLook::Glow, 0.3F);
        e.time = time;
        e.bursts[0].count = count;
        e.operations.push_back({Op::SetValue, 0, {std::move(place)}});
        stage.emitters = {e};
        return bright(stage.capture());
    };
    const auto x_of = [](float metres) { return 99.5F + 34.6F * metres; };
    ray::ParticleInput curve;
    curve.mode = ray::ParticleInput::Mode::Curve;
    curve.curve = {{-1, 0, 0}, {1, 0, 0}, {0, 0, 0}};
    CHECK(std::abs(at(curve, 0.0001).x - x_of(-1)) < 3.0F);
    CHECK(std::abs(at(curve, 0.5).x - x_of(0)) < 3.0F); // It lives for 2 s.
    CHECK(std::abs(at(curve, 1.0).x - x_of(1)) < 3.0F);
    CHECK(std::abs(at(curve, 1.5).x - x_of(0.5F)) < 3.0F);
    CHECK(at(between({-1, 0, 0}, {1, 0, 0}), 1.0, 60).count > at(curve, 1.0).count * 4);

    // The GPU and the CPU calculate the same.
    for (const char* formula :
         {"age * 0.5, 0, 0", "sin(age * 2) + 0.1, cos(pi) + 1, 0", "life ^ 2 * 2 - 1, 0, 0",
          "mix(-1, 1, smoothstep(0, 1, life)), 0, 0", "(age > 0.5) - 0.5, max(0, -3), 0",
          "-clamp(age * 3, 0, 1) + floor(1.9) / 2, 0, 0", "fract(2.75) % 0.5, 0, 0",
          "abs(-1) - sqrt(0.25) * step(0.2, age), min(0, 1), exp(0) - 1",
          "lifetime / 2 - sign(time), 0, 0"}) {
        CAPTURE(std::string(formula));
        for (const double time : {0.3, 1.1}) {
            scene::FormulaValues values{};
            values[0] = static_cast<float>(time);
            values[1] = values[0] / 2.0F;
            values[2] = 2.0F;
            values[3] = values[0];
            const auto steps = scene::compile_formula(formula, 3);
            REQUIRE(steps.ok());
            const Vec3 expected = scene::run_formula(steps.value(), values);
            CHECK(std::abs(at(calculated(formula, 3), time).x - x_of(expected.x)) < 3.0F);
        }
    }
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("The way of a particle does not depend on which moments are shown") {
    // Otherwise it would tremble.
    Stage stage;
    ray::ParticleEmitter e = still(ray::ParticleLook::Glow, 0.3F);
    e.operations.push_back({Op::AddVelocity, 0, {value({1, 1, 0})}});
    e.operations.push_back({Op::CurlNoise, 0, {value(3.0F), value(1.0F), value(0.2F)}});
    float x = 0.0F;
    float y = 0.0F;
    float fastest = 0.0F;
    for (int i = 0; i < 30; ++i) {
        e.time = 0.5 + 0.01 * i;
        stage.emitters = {e};
        const Seen seen = bright(stage.capture());
        if (i > 0) {
            fastest = std::max(fastest, std::hypot(seen.x - x, seen.y - y));
        }
        x = seen.x;
        y = seen.y;
    }
    CHECK(fastest < 2.5F);
}

TEST_CASE("Particles draw trails, and others begin where they die") {
    Stage stage;
    ray::ParticleEmitter e = still(ray::ParticleLook::Glow, 0.2F);
    e.operations.push_back({Op::AddVelocity, 0, {value({1, 0, 0})}});
    stage.emitters = {e};
    const Seen without = bright(stage.capture());
    stage.emitters[0].trail = ray::ParticleTrail{.length = 1.0F, .width = 1.0F};
    const Seen with = bright(stage.capture());
    CHECK(with.count > without.count + 60);
    CHECK(with.x < without.x - 5.0F); // Behind it.

    // The first one lives for 2 s and gets 2 m far. Then others take its place.
    ray::ParticleEmitter child = still(ray::ParticleLook::Glow, 0.2F);
    child.bursts.clear();
    child.source = ray::ParticleSource{.emitter = 0, .along = false, .count = 20, .speed = 0.0F};
    child.operations.push_back({Op::ConeVelocity, 0, {value(0.5F), value(180.0F)}});
    stage.emitters = {e, child};
    stage.emitters[0].time = stage.emitters[1].time = 1.9;
    CHECK(bright(stage.capture()).count < without.count * 2);
    stage.emitters[0].time = stage.emitters[1].time = 2.8;
    const Seen burst = bright(stage.capture());
    CHECK(burst.count > without.count * 4);
    CHECK(std::abs(burst.x - 168.7F) < 9.0F);
    // Along the way, they are everywhere that it has been.
    stage.emitters[1].source->along = true;
    stage.emitters[1].operations.pop_back();
    stage.emitters[0].time = stage.emitters[1].time = 1.5;
    const Seen way = bright(stage.capture());
    CHECK(way.count > without.count * 3);
    CHECK(way.x < 140.0F);
    // A source that does not exist, or has one itself, is ignored.
    stage.emitters[1].source->emitter = 7;
    CHECK(bright(stage.capture()).count <= without.count + 10);
    stage.emitters[1].source->emitter = 1;
    CHECK(bright(stage.capture()).count <= without.count + 10);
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
