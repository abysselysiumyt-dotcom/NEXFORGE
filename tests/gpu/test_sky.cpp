// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene/sky.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

constexpr ray::Extent extent{160, 120};

/// Looks along -Z, level, from 2 m above the ground.
Mat4 level_camera(float pitch = 0.0F, float height = 2.0F) {
    const Vec3 eye{0.0F, height, 5.0F};
    const Vec3 to{0.0F, height + std::sin(pitch), 5.0F - std::cos(pitch)};
    return perspective(radians(60.0F), 4.0F / 3.0F, 0.1F) * look_at(eye, to, {0, 1, 0});
}

struct World {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    std::vector<ray::Light> lights;
    std::vector<ray::DrawItem> draws;
    ray::FrameInput input;

    World() {
        input.extent = extent;
        input.view_projection = level_camera();
        input.lighting.emplace().exposure = 1.0F;
    }
    ray::Light& add_light(Vec3 to, float strength) {
        ray::Light& light = lights.emplace_back();
        light.direction = -normalise(to);
        light.strength = Vec3{1, 1, 1} * strength;
        return light;
    }
    Image capture() {
        input.draws = draws;
        input.lighting->lights = lights;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return *std::move(image).value();
    }
};

std::array<double, 3> average(const Image& image, std::uint32_t x0, std::uint32_t y0,
                              std::uint32_t x1, std::uint32_t y1) {
    std::array<double, 3> sum{};
    for (std::uint32_t y = y0; y < y1; ++y) {
        for (std::uint32_t x = x0; x < x1; ++x) {
            for (std::size_t c = 0; c < 3; ++c) {
                sum.at(c) += image.at(x, y).at(c);
            }
        }
    }
    for (double& c : sum) {
        c /= static_cast<double>((x1 - x0) * (y1 - y0));
    }
    return sum;
}

double sum(const std::array<double, 3>& c) { return c[0] + c[1] + c[2]; }

} // namespace

TEST_CASE("The sky is blue by day, red at sunset and dark at night with stars") {
    World world;
    world.input.lighting->sky.emplace().sun = 0;
    world.add_light({0.3F, 0.8F, 0.4F}, 2.2F); // Behind the camera.
    world.input.view_projection = level_camera(radians(35.0F));
    const auto day = average(world.capture(), 0, 0, 160, 120);
    CHECK(day[2] > day[0] * 1.3);
    CHECK(day[2] > 80);

    world.lights[0].direction = -normalise(Vec3{0.0F, 0.03F, -1.0F});
    world.input.view_projection = level_camera();
    const auto sunset = average(world.capture(), 60, 40, 100, 55);
    CHECK(sunset[0] > sunset[2] * 1.3);

    world.lights[0].direction = -normalise(Vec3{0.0F, -0.8F, 0.6F});
    world.input.view_projection = level_camera(radians(45.0F));
    const Image night = world.capture();
    CHECK(sum(average(night, 0, 0, 160, 120)) < sum(day) * 0.4);
    const auto brightest = [](const Image& image) {
        int most = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            most = std::max<int>(most, image.pixels[i]);
        }
        return most;
    };
    CHECK(brightest(night) > 60);
    world.input.lighting->sky->stars = 0.0F;
    CHECK(brightest(world.capture()) < 30);
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Sun and moon are where their lights come from") {
    World world;
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.stars = 0.0F;
    const Vec3 ahead{0.0F, std::sin(radians(30.0F)), -std::cos(radians(30.0F))};
    world.input.view_projection = level_camera(radians(30.0F));
    world.add_light(ahead, 2.2F);
    sky.sun = 0;
    const Image sun = world.capture();
    CHECK(sun.at(80, 60)[0] > 240);
    CHECK(sun.at(80, 60)[1] > 230);
    CHECK(sun.at(10, 60)[0] < 200);

    sky.sun.reset();
    sky.moon = 0;
    world.lights[0].strength = {0.3F, 0.35F, 0.5F};
    const Image moon = world.capture();
    CHECK(sum(average(moon, 78, 58, 82, 62)) > 3.0 * sum(average(moon, 5, 58, 9, 62)));
    // Neither shines through the ground.
    sky.sun = 0;
    sky.moon.reset();
    world.lights[0] = {ray::Light::Type::Directional, {}, {0.0F, 0.3F, 0.95F}, {3, 3, 3}};
    world.input.view_projection = level_camera(radians(-17.5F));
    const Image below = world.capture();
    CHECK(below.at(80, 60)[0] < 60);
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Light of a low sun is weaker and redder on objects, and none comes from below") {
    World world;
    const auto plane = world.renderer->create_mesh(geometry::make_plane()).value();
    // Faces the camera.
    world.draws.push_back({plane, translation({0, 2, 0}) * rotation(Vec3{1, 0, 0}, radians(90.0F)) *
                                      scaling({4, 1, 4})});
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.brightness = 0.0F;
    sky.stars = 0.0F;
    sky.sun = 0;
    world.add_light({0.0F, 0.8F, 0.6F}, 1.0F);
    const auto wall = [&] { return average(world.capture(), 70, 50, 90, 70); };
    const auto high = wall();
    CHECK(high[0] > 100);
    world.lights[0].direction = -normalise(Vec3{0.0F, 0.05F, 1.0F});
    const auto low = wall();
    CHECK(low[0] > low[2] * 1.5);
    CHECK(high[0] < high[2] * 1.3);
    world.lights[0].direction = -normalise(Vec3{0.0F, -0.3F, 1.0F});
    CHECK(sum(wall()) < 25);
}

TEST_CASE("Clouds cover the sky as told, drift, and are lit by the sun") {
    World world;
    world.add_light({0.5F, 0.8F, 0.4F}, 2.2F);
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.sun = 0;
    world.input.view_projection = level_camera(radians(40.0F));
    const Image clear = world.capture();
    const auto changed = [&](const Image& other) {
        int count = 0;
        for (std::uint32_t y = 0; y < extent.height; ++y) {
            for (std::uint32_t x = 0; x < extent.width; ++x) {
                count += std::abs(clear.at(x, y)[0] - other.at(x, y)[0]) > 12 ? 1 : 0;
            }
        }
        return static_cast<double>(count) / (extent.width * extent.height);
    };
    sky.clouds.emplace().coverage = 0.0F;
    CHECK(changed(world.capture()) == 0.0);
    sky.clouds->coverage = 0.4F;
    const Image some = world.capture();
    CHECK(changed(some) > 0.1);
    sky.clouds->coverage = 1.0F;
    CHECK(changed(world.capture()) > 0.9);
    CHECK(changed(world.capture()) > changed(some));
    sky.clouds->coverage = 0.4F;
    CHECK(world.capture().pixels == some.pixels); // The same again, not what was kept.
    sky.clouds->drift = {4000.0F, 0.0F};
    CHECK(world.capture().pixels != some.pixels);
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Fog hides far things more than near ones, and lies low") {
    World world;
    const auto cube = world.renderer->create_mesh(geometry::make_cube()).value();
    world.input.clear_colour = {0.5F, 0.5F, 0.5F, 1.0F};
    world.input.lighting->ambient_sky = {0.5F, 0.5F, 0.5F};
    const auto black_at = [&](float x, float y, float z) {
        world.draws.push_back({cube, translation({x, y, z}) * scaling({1, 1, 1}), {0, 0, 0}});
    };
    black_at(-1.0F, 2.0F, 0.0F); // 5 m away.
    black_at(0.0F, 2.0F, -45.0F);
    world.draws.back().transform = translation({12, 2, -45}) * scaling({10, 10, 10});
    const auto near = [&](const Image& i) { return sum(average(i, 52, 55, 58, 65)); };
    const auto far = [&](const Image& i) { return sum(average(i, 100, 55, 106, 65)); };
    const Image clean = world.capture();
    CHECK(near(clean) < 150);
    CHECK(far(clean) < 150);
    ray::Fog& fog = world.input.lighting->fog.emplace();
    fog.density = 0.03F;
    fog.falloff = 0.05F;
    const Image foggy = world.capture();
    CHECK(far(foggy) > near(foggy) + 100);
    CHECK(near(foggy) > near(clean));
    fog.colour = {1.0F, 0.0F, 0.0F};
    const auto red = average(world.capture(), 100, 55, 106, 65);
    CHECK(red[0] > red[2] * 1.8);
    // From high above, the same distance is clear.
    fog.colour = {1.0F, 1.0F, 1.0F};
    fog.falloff = 0.5F;
    for (ray::DrawItem& draw : world.draws) {
        draw.transform = translation({0, 60, 0}) * draw.transform;
    }
    world.input.view_projection = level_camera(0.0F, 62.0F);
    CHECK(std::abs(far(world.capture()) - far(clean)) < 6);
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Things throw shadows, but not onto themselves") {
    World world;
    const auto cube = world.renderer->create_mesh(geometry::make_cube()).value();
    const auto plane = world.renderer->create_mesh(geometry::make_plane()).value();
    const Vec3 eye{0, 12, 0.01F};
    world.input.view_projection =
        perspective(radians(60.0F), 4.0F / 3.0F, 0.1F) * look_at(eye, {}, {0, 0, -1});
    world.draws.push_back({plane, scaling({40, 1, 40}), {0.5F, 0.5F, 0.5F}});
    // From the left, so that the shadow is to the right.
    ray::Light& light = world.add_light({-1.0F, 1.0F, 0.0F}, 1.0F);
    const Image empty = world.capture();
    light.shadows = true;
    // A floor alone looks the same everywhere, with and without.
    const Image alone = world.capture();
    int spots = 0;
    for (std::uint32_t y = 0; y < extent.height; ++y) {
        for (std::uint32_t x = 0; x < extent.width; ++x) {
            spots += std::abs(alone.at(x, y)[0] - empty.at(x, y)[0]) > 2 ? 1 : 0;
        }
    }
    CHECK(spots == 0);

    world.draws.push_back({cube, translation({-2, 3, 0}) * scaling({2, 2, 2})});
    // 3 m up means 3 m to the right: a shadow around x = 1. One metre is 8.7 pixels.
    const auto grey = [&](const Image& i, float x, float z) {
        const auto px = static_cast<std::uint32_t>(std::lround(80.0F + x * 8.66F));
        const auto py = static_cast<std::uint32_t>(std::lround(60.0F + z * 8.66F));
        return sum(average(i, px - 1, py - 1, px + 2, py + 2)) / 3.0;
    };
    const Image shaded = world.capture();
    CHECK(grey(shaded, 1.0F, 0.0F) < grey(empty, 1.0F, 0.0F) - 40);
    CHECK(grey(shaded, 1.0F, 3.0F) == doctest::Approx(grey(empty, 1.0F, 3.0F)).epsilon(0.02));
    CHECK(grey(shaded, 6.0F, 0.0F) == doctest::Approx(grey(empty, 6.0F, 0.0F)).epsilon(0.02));
    // The lit top of the cube has no shadow on it.
    light.shadows = false;
    const Image without = world.capture();
    CHECK(grey(without, 1.0F, 0.0F) > grey(shaded, 1.0F, 0.0F) + 40);
    CHECK(grey(shaded, -2.6F, 0.0F) == doctest::Approx(grey(without, -2.6F, 0.0F)).epsilon(0.02));

    // Holes in a picture let the light through, and so do things without light.
    light.shadows = true;
    world.draws.back().lit = false;
    CHECK(grey(world.capture(), 1.0F, 0.0F) ==
          doctest::Approx(grey(empty, 1.0F, 0.0F)).epsilon(0.02));
    world.draws.back().lit = true;
    const Image see_through{1, 1, {255, 255, 255, 0}};
    const auto texture = world.renderer->create_texture(see_through).value();
    ray::MaterialTextures textures;
    textures.colour = texture;
    world.draws.back().material = world.renderer->create_material(textures).value();
    world.draws.back().surface.alpha_cutoff = 0.5F;
    CHECK(grey(world.capture(), 1.0F, 0.0F) ==
          doctest::Approx(grey(empty, 1.0F, 0.0F)).epsilon(0.02));
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Skies of several pictures and sizes do not get mixed up") {
    World world;
    world.add_light({0.3F, 0.6F, -0.7F}, 2.2F).shadows = true;
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.sun = 0;
    sky.clouds.emplace().coverage = 0.6F;
    world.input.view_projection = level_camera(radians(25.0F));
    const Image alone = world.capture();
    // A view into a texture, larger than the window, with another sky.
    const auto target = world.renderer->create_render_texture({400, 300}).value();
    ray::Lighting other = *world.input.lighting;
    other.sky->clouds->coverage = 0.9F;
    other.sky->brightness = 3.0F;
    const ray::OffscreenView view{target, {},           level_camera(radians(60.0F)),
                                  {},     std::nullopt, other};
    world.input.offscreen_views = {&view, 1};
    const Image together = world.capture();
    int different = 0;
    for (std::size_t i = 0; i < alone.pixels.size(); ++i) {
        different += std::abs(alone.pixels[i] - together.pixels[i]) > 2 ? 1 : 0;
    }
    CHECK(different == 0);
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("The sky of a scene reaches the renderer") {
    const auto renderer = make_renderer();
    const auto scene_renderer = SceneRenderer::create(*renderer).value();
    scene::Scene scene;
    CHECK_FALSE(scene_renderer->collect(scene).lighting.has_value());
    scene::add_sky(scene);
    const auto picture = scene_renderer->collect(scene, 10.0F);
    REQUIRE(picture.lighting.has_value());
    REQUIRE(picture.lighting->sky.has_value());
    const ray::Sky& sky = *picture.lighting->sky;
    REQUIRE((sky.sun && sky.moon && sky.clouds && picture.lighting->fog));
    const auto lights = picture.lighting->lights;
    REQUIRE(lights.size() == 2);
    CHECK(lights[*sky.sun].strength.x > lights[*sky.moon].strength.x);
    CHECK(lights[*sky.sun].shadows);
    CHECK(lights[*sky.sun].direction.y < -0.3F);
    // 20 m/s towards +X: after 10 s, what was above x = -200 is above x = 0.
    CHECK(sky.clouds->drift.x == doctest::Approx(-200.0F));
    CHECK(std::abs(sky.clouds->drift.y) < 0.01F);
}

TEST_CASE("By day there are no stars, and the moon lights nothing") {
    World world;
    ray::Sky& sky = world.input.lighting->sky.emplace();
    world.add_light({0.0F, 0.8F, 0.6F}, 2.0F);
    sky.sun = 0;
    sky.stars = 0.0F;
    world.input.view_projection = level_camera(radians(45.0F));
    const Image without = world.capture();
    sky.stars = 50.0F;
    CHECK(world.capture().pixels == without.pixels);

    // From the left, on a ball that the sun lights from behind the camera.
    const auto ball = world.renderer->create_mesh(geometry::make_sphere(0.5F, 32, 16)).value();
    world.input.view_projection = level_camera();
    world.draws.push_back({ball, translation({0, 2, 2})});
    world.add_light({-1.0F, 0.4F, 0.0F}, 3.0F);
    const auto left_side = [&] { return sum(average(world.capture(), 62, 55, 68, 65)); };
    sky.stars = 0.0F;
    sky.moon.reset();
    world.lights[1].strength = {};
    const double sun_only = left_side();
    sky.moon = 1;
    world.lights[1].strength = {3, 3, 3};
    CHECK(left_side() == doctest::Approx(sun_only).epsilon(0.02));
    // At night it does.
    world.lights[0].direction = {0.0F, 0.8F, -0.6F};
    const double moonlit = left_side();
    world.lights[1].strength = {};
    CHECK(moonlit > left_side() + 100);
}

TEST_CASE("The moon does not shine through the ground") {
    World world;
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.stars = 0.0F;
    sky.moon = 0;
    world.add_light({0.0F, -0.3F, -0.95F}, 1.0F);
    world.input.view_projection = level_camera(radians(-17.5F));
    const Image image = world.capture();
    CHECK(sum(average(image, 78, 58, 82, 62)) ==
          doctest::Approx(sum(average(image, 20, 58, 24, 62))).epsilon(0.05));
}

TEST_CASE("An overcast sky dims the sun on the ground") {
    World world;
    const auto plane = world.renderer->create_mesh(geometry::make_plane()).value();
    world.draws.push_back({plane, scaling({400, 1, 400}), {0.4F, 0.4F, 0.4F}});
    world.add_light({0.0F, 0.8F, 0.6F}, 2.0F);
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.sun = 0;
    const auto ground = [&] { return sum(average(world.capture(), 60, 90, 100, 110)); };
    const double clear = ground();
    sky.clouds.emplace().coverage = 0.4F;
    CHECK(ground() == doctest::Approx(clear).epsilon(0.02));
    sky.clouds->coverage = 1.0F;
    CHECK(ground() < clear * 0.75);
}

TEST_CASE("The sky is painted again when only the sun has moved") {
    World world;
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.sun = 0;
    world.input.view_projection = level_camera(radians(30.0F));
    world.add_light({0.0F, 0.9F, 0.4F}, 2.0F);
    (void)world.capture();
    world.lights[0].direction = -normalise(Vec3{0.9F, 0.2F, 0.4F});
    const Image moved = world.capture();
    World fresh;
    fresh.input.lighting->sky = sky;
    fresh.input.view_projection = world.input.view_projection;
    fresh.lights = world.lights;
    CHECK(moved.pixels == fresh.capture().pixels);
}

TEST_CASE("Smooth edges have shades between both sides, and everything else stays the same") {
    World world;
    const auto cube = world.renderer->create_mesh(geometry::make_cube()).value();
    world.input.lighting->ambient_sky = {0.5F, 0.5F, 0.5F};
    world.input.lighting->ambient_ground = {0.5F, 0.5F, 0.5F};
    ray::DrawItem item{cube,
                       translation({0, 2, 0}) * rotation(Vec3{0, 0, 1}, 0.2F) * scaling({3, 3, 1})};
    const auto shown = [&](bool smooth) {
        const auto target =
            world.renderer->create_render_texture({extent.width, extent.height}, smooth).value();
        ray::OffscreenView view{target,     {},           level_camera(),
                                {&item, 1}, std::nullopt, world.input.lighting};
        const auto w = static_cast<float>(extent.width);
        const auto h = static_cast<float>(extent.height);
        const std::array<ray::UiVertex, 4> vertices{{{{0, 0}, {0, 0}, 0xFFFFFFFFU},
                                                     {{w, 0}, {1, 0}, 0xFFFFFFFFU},
                                                     {{w, h}, {1, 1}, 0xFFFFFFFFU},
                                                     {{0, h}, {0, 1}, 0xFFFFFFFFU}}};
        const std::array<std::uint16_t, 6> indices{0, 1, 2, 0, 2, 3};
        const ray::UiCommand command{target, {0, 0}, {w, h}, 0, 6, 0};
        const ray::UiDrawList list{vertices, indices, {&command, 1}};
        ray::FrameInput input;
        input.extent = extent;
        input.offscreen_views = {&view, 1};
        input.ui.lists = {&list, 1};
        // Twice, since the second frame uses the same images again.
        REQUIRE(world.renderer->render(input).ok());
        Image image = *world.renderer->render_and_capture(input).value();
        REQUIRE(world.renderer->destroy_texture(target).ok());
        return image;
    };
    const Image hard = shown(false);
    const Image smooth = shown(true);
    const int inside = hard.at(80, 60)[0];
    const int outside = hard.at(2, 2)[0];
    REQUIRE(inside > outside + 80);
    const auto between = [&](const Image& image) {
        int count = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            count += image.pixels[i] > outside + 10 && image.pixels[i] < inside - 10 ? 1 : 0;
        }
        return count;
    };
    CHECK(between(hard) == 0);
    CHECK(between(smooth) > 50);
    int different = 0;
    for (std::size_t i = 0; i < hard.pixels.size(); i += 4) {
        different += std::abs(hard.pixels[i] - smooth.pixels[i]) > 2 ? 1 : 0;
    }
    CHECK(different < 400); // Only along the edges.
    check_no_validation_messages(*world.renderer);
}

TEST_CASE("Clouds throw shadows on the ground when told to") {
    World world;
    const auto plane = world.renderer->create_mesh(geometry::make_plane()).value();
    world.draws.push_back({plane, scaling({40000, 1, 40000}), {0.4F, 0.4F, 0.4F}});
    world.add_light({0.2F, 0.9F, 0.1F}, 2.0F);
    ray::Sky& sky = world.input.lighting->sky.emplace();
    sky.sun = 0;
    sky.clouds.emplace().coverage = 0.4F;
    // From below the clouds, straight down on some square kilometres.
    world.input.view_projection = perspective(radians(100.0F), 4.0F / 3.0F, 0.1F) *
                                  look_at({0, 1400, 0}, {0, 0, 0.1F}, {0, 0, -1});
    const auto range = [&](const Image& image) {
        int least = 255;
        int most = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            least = std::min<int>(least, image.pixels[i]);
            most = std::max<int>(most, image.pixels[i]);
        }
        return most - least;
    };
    const Image without = world.capture();
    const int even = range(without);
    CHECK(even < 25);
    sky.clouds->shadows = 1.0F;
    const Image with = world.capture();
    const int full = range(with);
    CHECK(full > even + 40);
    sky.clouds->shadows = 0.4F;
    CHECK(range(world.capture()) < full);
    CHECK(range(world.capture()) > even);
    // They follow the clouds.
    sky.clouds->shadows = 1.0F;
    sky.clouds->drift = {1500.0F, 0.0F};
    CHECK(world.capture().pixels != with.pixels);
    check_no_validation_messages(*world.renderer);
}
