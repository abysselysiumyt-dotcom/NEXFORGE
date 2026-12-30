// SPDX-License-Identifier: Apache-2.0
//
// The shading, compared with what physics or simple geometry predicts.
#include "gpu_test.hpp"

#include "../support/gltf_builder.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/geometry/primitives.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <array>
#include <cmath>
#include <filesystem>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

constexpr Vec3 none{};
constexpr Vec3 white{1.0F, 1.0F, 1.0F};

ray::Lighting only(std::span<const ray::Light> lights) {
    ray::Lighting lighting;
    lighting.lights = lights;
    lighting.ambient_sky = none;
    lighting.ambient_ground = none;
    return lighting;
}

/// A square of 2 x 2 m that fills the whole picture, facing the camera, which is on the
/// +Z axis.
struct Wall {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::DrawItem item;
    // Slightly less than the square, so that no edge is visible.
    Mat4 camera = scene::OrbitCamera({}, 2.2F, 0.0F, 0.0F).view_projection(1.0F);

    Wall() {
        geometry::MeshData mesh;
        const Vec3 normal{0.0F, 0.0F, 1.0F};
        mesh.vertices = {{{-1.0F, -1.0F, 0.0F}, normal, white, {0.0F, 1.0F}},
                         {{1.0F, -1.0F, 0.0F}, normal, white, {1.0F, 1.0F}},
                         {{1.0F, 1.0F, 0.0F}, normal, white, {1.0F, 0.0F}},
                         {{-1.0F, 1.0F, 0.0F}, normal, white, {0.0F, 0.0F}}};
        mesh.indices = {0, 1, 2, 0, 2, 3};
        item.mesh = renderer->create_mesh(mesh).value();
        item.surface.roughness = 1.0F;
    }

    Image capture(const ray::Lighting& lighting) {
        ray::FrameInput input{{100, 100}, {}, camera, {&item, 1}};
        input.lighting = lighting;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
    ray::MaterialHandle material(const ray::MaterialTextures& textures) {
        return renderer->create_material(textures).value();
    }
};

/// Linear light of a pixel.
float light_at(const Image& image, std::uint32_t x, std::uint32_t y, std::size_t channel = 0) {
    const float value = static_cast<float>(image.at(x, y).at(channel)) / 255.0F;
    return linear_from_srgb({value, value, value}).x;
}

/// What the tone mapping makes of a grey of 0.08 to 0.8.
float shown(float light) { return light - 0.04F; }

} // namespace

TEST_CASE("A white object in even light cannot be told from it") {
    // The "white furnace": whatever comes in has to go out, for every roughness, metal or not.
    const auto renderer = make_renderer();
    const auto sphere = renderer->create_mesh(geometry::make_sphere()).value();
    const Mat4 camera = scene::OrbitCamera({}, 1.6F, 0.0F, 0.0F).view_projection(1.0F);
    ray::Lighting even;
    even.ambient_sky = {0.5F, 0.5F, 0.5F};
    even.ambient_ground = even.ambient_sky;
    for (const float metallic : {0.0F, 1.0F}) {
        for (const float roughness : {0.0F, 0.3F, 0.6F, 1.0F}) {
            ray::DrawItem item{sphere, {}, white};
            item.surface.metallic = metallic;
            item.surface.roughness = roughness;
            ray::FrameInput input{{120, 120}, {}, camera, {&item, 1}};
            input.lighting = even;
            const Image image = *renderer->render_and_capture(input).value();
            float least = 1.0F;
            float most = 0.0F;
            for (std::uint32_t y = 0; y < 120; ++y) {
                for (std::uint32_t x = 0; x < 120; ++x) {
                    if (image.at(x, y)[0] != 0) {
                        least = std::min(least, light_at(image, x, y));
                        most = std::max(most, light_at(image, x, y));
                    }
                }
            }
            CAPTURE(metallic);
            CAPTURE(roughness);
            CHECK(least == doctest::Approx(shown(0.5F)).epsilon(0.02));
            CHECK(most == doctest::Approx(shown(0.5F)).epsilon(0.02));
        }
    }
    check_no_validation_messages(*renderer);
}

TEST_CASE("Directional light follows the cosine, and point light the square of the distance") {
    Wall wall;
    const float half = 0.5F;
    const auto brightness = [&](const ray::Light& light) {
        return light_at(wall.capture(only({&light, 1})), 50, 50);
    };
    ray::Light sun;
    sun.strength = {half, half, half};
    sun.direction = {0.0F, 0.0F, -1.0F};
    // The colour is white, of which 4% is reflected as a highlight instead.
    const float straight = brightness(sun);
    CHECK(straight == doctest::Approx(shown(half)).epsilon(0.05));
    sun.direction = {0.0F, -std::sin(radians(60.0F)), -std::cos(radians(60.0F))};
    CHECK(brightness(sun) + 0.04F == doctest::Approx((straight + 0.04F) * 0.5F).epsilon(0.05));
    sun.direction = {0.0F, 0.0F, 1.0F}; // From behind.
    CHECK(brightness(sun) == 0.0F);

    ray::Light lamp;
    lamp.type = ray::Light::Type::Point;
    lamp.strength = {half, half, half};
    lamp.position = {0.0F, 0.0F, 1.0F};
    CHECK(brightness(lamp) == doctest::Approx(straight).epsilon(0.02));
    lamp.position = {0.0F, 0.0F, 2.0F};
    CHECK(brightness(lamp) + 0.04F == doctest::Approx((straight + 0.04F) * 0.25F).epsilon(0.05));
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("Two lights add up, and each view has its own") {
    Wall wall;
    ray::Light red;
    red.direction = {0.0F, 0.0F, -1.0F};
    red.strength = {0.3F, 0.0F, 0.0F};
    ray::Light green = red;
    green.strength = {0.0F, 0.3F, 0.0F};
    const std::array both{red, green};
    const auto pixel = wall.capture(only(both)).at(50, 50);
    CHECK(pixel[0] > 100);
    CHECK(pixel[0] == pixel[1]);
    CHECK(pixel[2] < 10);

    // Two offscreen views in one frame, the first with the green light and the second with
    // the red one.
    const auto first = wall.renderer->create_render_texture({100, 100}).value();
    const auto second = wall.renderer->create_render_texture({100, 100}).value();
    std::array lit_views{ray::OffscreenView{first, {}, wall.camera, {&wall.item, 1}},
                         ray::OffscreenView{second, {}, wall.camera, {&wall.item, 1}}};
    lit_views[0].lighting = only({&green, 1});
    lit_views[1].lighting = only({&red, 1});
    for (const auto& [target, channel] : {std::pair{first, 1U}, std::pair{second, 0U}}) {
        ray::DrawItem screen = wall.item;
        screen.lit = false;
        screen.material = wall.material({.colour = target});
        const std::array draws{screen};
        ray::FrameInput input{{100, 100}, {}, wall.camera, draws, lit_views};
        const auto seen = wall.renderer->render_and_capture(input).value()->at(50, 50);
        CHECK(seen.at(channel) > 100);
        CHECK(seen.at(1 - channel) < 10);
    }
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("Pictures are the right way up, repeat, and are cut out by alpha") {
    Wall wall;
    // Red and green on top, blue and see-through below.
    const Image image{2,
                      2,
                      {255, 0, 0, 255, 0, 255, 0, 255, //
                       0, 0, 255, 255, 0, 0, 0, 0}};
    const auto texture =
        wall.renderer->create_texture(image, {.mipmaps = false, .smooth = false}).value();
    wall.item.lit = false;
    wall.item.material = wall.material({.colour = texture});
    wall.item.surface.alpha_cutoff = 0.5F;
    ray::FrameInput input{{100, 100}, {1.0F, 1.0F, 1.0F, 1.0F}, wall.camera, {&wall.item, 1}};
    const Image seen = *wall.renderer->render_and_capture(input).value();
    using Pixel = std::array<std::uint8_t, 4>;
    CHECK(seen.at(25, 25) == Pixel{255, 0, 0, 255});
    CHECK(seen.at(75, 25) == Pixel{0, 255, 0, 255});
    CHECK(seen.at(25, 75) == Pixel{0, 0, 255, 255});
    CHECK(seen.at(75, 75) == Pixel{255, 255, 255, 255}); // The background.

    // A texture stays until no material uses it.
    CHECK_FALSE(wall.renderer->destroy_texture(texture).ok());
    REQUIRE(wall.renderer->destroy_material(wall.item.material).ok());
    CHECK(wall.renderer->destroy_texture(texture).ok());
    CHECK_FALSE(wall.renderer->render(input).ok()); // The material is gone.
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("Mipmaps turn a fine pattern into its average light") {
    Wall wall;
    Image board{256, 256, {}};
    for (std::uint32_t y = 0; y < 256; ++y) {
        for (std::uint32_t x = 0; x < 256; ++x) {
            const std::uint8_t value = (x + y) % 2 == 0 ? 255 : 0;
            board.pixels.insert(board.pixels.end(), {value, value, value, 255});
        }
    }
    wall.item.lit = false;
    wall.item.material =
        wall.material({.colour = wall.renderer->create_texture(board, {.mipmaps = true}).value()});
    const Image seen = wall.capture({});
    for (const std::uint32_t at : {20U, 50U, 77U}) {
        CHECK(light_at(seen, at, at) == doctest::Approx(0.5).epsilon(0.03));
    }
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("A normal map bends the light the right way, also on mirrored objects") {
    Wall wall;
    ray::Light sun;
    sun.strength = {0.5F, 0.5F, 0.5F};
    // The normals lean to the right of the picture, or to its top.
    const auto map = [&](std::uint8_t r, std::uint8_t g) {
        return wall.material(
            {.normal =
                 wall.renderer->create_texture({1, 1, {r, g, 218, 255}}, {.srgb = false}).value()});
    };
    const auto brightness = [&](Vec3 to_light) {
        sun.direction = normalise(-to_light);
        return light_at(wall.capture(only({&sun, 1})), 50, 50);
    };
    const Vec3 right{1.0F, 0.0F, 1.0F};
    const Vec3 left{-1.0F, 0.0F, 1.0F};
    const Vec3 up{0.0F, 1.0F, 1.0F};
    const Vec3 down{0.0F, -1.0F, 1.0F};
    wall.item.material = map(218, 128);
    CHECK(brightness(right) > brightness(left) + 0.2F);
    CHECK(brightness(up) == doctest::Approx(brightness(down)).epsilon(0.05));
    wall.item.material = map(128, 218);
    CHECK(brightness(up) > brightness(down) + 0.2F);
    // A strength of 0 switches it off.
    wall.item.surface.normal_strength = 0.0F;
    CHECK(brightness(up) == doctest::Approx(brightness(down)).epsilon(0.02));
    wall.item.surface.normal_strength = 1.0F;

    // Mirrored, the picture is the other way round, and its bumps with it.
    wall.item.material = map(218, 128);
    wall.item.transform = scaling({-1.0F, 1.0F, 1.0F});
    CHECK(brightness(left) > brightness(right) + 0.2F);
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("Backs are drawn and lit only when a surface has two sides") {
    Wall wall;
    wall.item.transform = rotation(quat_from_euler({0.0F, radians(180.0F), 0.0F}));
    ray::Light sun;
    sun.direction = {0.0F, 0.0F, -1.0F};
    sun.strength = {0.5F, 0.5F, 0.5F};
    CHECK(light_at(wall.capture(only({&sun, 1})), 50, 50) == 0.0F);
    wall.item.surface.double_sided = true;
    CHECK(light_at(wall.capture(only({&sun, 1})), 50, 50) ==
          doctest::Approx(shown(0.5F)).epsilon(0.05));
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("Metal, roughness, occlusion and glow come from the right channels") {
    Wall wall;
    const auto plain = [&](std::array<std::uint8_t, 4> pixel, bool srgb = false) {
        return wall.renderer
            ->create_texture({1, 1, {pixel[0], pixel[1], pixel[2], pixel[3]}}, {.srgb = srgb})
            .value();
    };
    ray::Lighting even;
    even.ambient_sky = {0.5F, 0.5F, 0.5F};
    even.ambient_ground = even.ambient_sky;

    wall.item.material = wall.material({.occlusion = plain({128, 255, 255, 255})});
    CHECK(light_at(wall.capture(even), 50, 50) == doctest::Approx(shown(0.251F)).epsilon(0.03));
    wall.item.surface.occlusion_strength = 0.0F;
    CHECK(light_at(wall.capture(even), 50, 50) == doctest::Approx(shown(0.5F)).epsilon(0.03));

    // A black surface that is not metal still reflects a little. A black metal does not.
    wall.item.colour = none;
    wall.item.surface.metallic = 1.0F;
    wall.item.material = wall.material({.metallic_roughness = plain({255, 255, 0, 255})});
    const auto plastic = wall.capture(even).at(50, 50);
    wall.item.material = wall.material({.metallic_roughness = plain({0, 255, 255, 255})});
    const auto metal = wall.capture(even).at(50, 50);
    CHECK(plastic[0] > metal[0]);

    wall.item.surface.emission = {0.5F, 0.5F, 0.5F};
    wall.item.material = wall.material({.emission = plain({255, 0, 255, 255}, true)});
    const Image glowing = wall.capture(only({}));
    CHECK(light_at(glowing, 50, 50, 0) > 0.4F);
    CHECK(light_at(glowing, 50, 50, 1) < 0.02F);
    check_no_validation_messages(*wall.renderer);
}

TEST_CASE("A model is loaded once, drawn, picked, and reloaded when its file changes") {
    const auto renderer = make_renderer();
    auto scene_renderer = SceneRenderer::create(*renderer).value();
    const auto file = std::filesystem::temp_directory_path() / "nexforge_square.glb";
    REQUIRE(write_file_atomic(file, test::square_glb()).ok());
    const AssetId id = AssetId::generate();
    int asked = 0;
    ModelCache& models = scene_renderer->models();
    models.set_finder([&](AssetId wanted) {
        ++asked;
        return wanted == id ? std::optional(file) : std::nullopt;
    });

    scene::Scene scene;
    scene::Components components;
    components.model = scene::ModelComponent{id};
    const auto first = scene.create("First");
    const auto second = scene.create("Second");
    REQUIRE(scene.set_components(first, components).ok());
    REQUIRE(scene.set_components(second, components).ok());
    REQUIRE(scene.set_local(second, {{5.0F, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());

    ray::Lighting even;
    even.ambient_sky = {0.5F, 0.5F, 0.5F};
    even.ambient_ground = even.ambient_sky;
    const Mat4 camera =
        scene::OrbitCamera({0.0F, 1.0F, 0.0F}, 4.0F, 0.0F, 0.0F).view_projection(1.0F);
    ray::FrameInput input{{100, 100}, {}, camera, scene_renderer->collect(scene).draws};
    input.lighting = even;
    CHECK(input.draws.size() == 2);
    CHECK(asked == 1);
    CHECK(renderer->stats().textures == 2);
    const Image image = *renderer->render_and_capture(input).value();
    CHECK(image.at(35, 50)[0] > 100); // Red on the left, green on the right.
    CHECK(image.at(35, 50)[1] < 60);
    CHECK(image.at(65, 50)[1] > 100);
    CHECK(image.at(65, 50)[0] < 60);

    // The normal map says "flat", so light from the left and from the right are mirror
    // images of each other.
    ray::Light sun;
    sun.direction = normalise(Vec3{-0.4F, 0.0F, -1.0F});
    input.lighting = only({&sun, 1});
    const int from_right = renderer->render_and_capture(input).value()->at(65, 50)[1];
    sun.direction.x = -sun.direction.x;
    const int from_left = renderer->render_and_capture(input).value()->at(34, 50)[0];
    CHECK(from_right > 30);
    CHECK(std::abs(from_right - from_left) < 10);

    const ScenePicker picker(&models);
    const geometry::Ray ray{{5.5F, 1.5F, 3.0F}, {0.0F, 0.0F, -1.0F}};
    const auto hit = picker.pick(scene, ray);
    REQUIRE(hit.has_value());
    CHECK(hit->entity == second);
    CHECK(hit->distance == doctest::Approx(3.0));
    CHECK(picker.outline(scene, first, {}).size() == 12);
    CHECK(picker.centre(scene, second) == Vec3{5.0F, 1.0F, 0.0F});

    models.refresh(); // Nothing changed.
    CHECK(renderer->stats().meshes == 4);
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) +
                                               std::chrono::seconds(5));
    models.refresh();
    CHECK(renderer->stats().meshes == 3);
    REQUIRE(write_file_atomic(file, "broken").ok());
    CHECK(scene_renderer->collect(scene).draws.empty());
    CHECK_FALSE(models.problem(id).empty());
    std::filesystem::remove(file);
    models.refresh();
    CHECK(scene_renderer->collect(scene).draws.empty());
    CHECK_FALSE(models.problem(id).empty());
    CHECK(models.get(AssetId{7, 7}) == nullptr);
    CHECK(models.problem(AssetId{7, 7}).find("not in the project") != std::string::npos);
    REQUIRE(write_file_atomic(file, test::square_glb()).ok());
    models.refresh();
    CHECK(scene_renderer->collect(scene).draws.size() == 2);
    std::filesystem::remove(file);

    scene_renderer.reset();
    CHECK(renderer->stats().meshes == 0);
    CHECK(renderer->stats().textures == 0);
    CHECK(renderer->stats().materials == 0);
    check_no_validation_messages(*renderer);
}
