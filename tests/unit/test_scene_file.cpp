// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene/water.hpp"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <filesystem>
#include <limits>
#include <random>
#include <string>

using namespace nf;
using namespace nf::scene;

namespace {

Scene sample_scene() {
    Scene scene;
    const Entity table = scene.create("Table \"round\"\n\\ \u092E\u0947\u091C");
    const Entity lamp = scene.create("Lamp", table);
    (void)scene.create("Bulb", lamp);
    const Entity floor = scene.create("");
    REQUIRE(scene.set_shape(table, ShapeComponent{Shape::Cube, {0.1F, 1.0F / 3.0F, 1e-7F}}).ok());
    REQUIRE(scene.set_shape(floor, ShapeComponent{Shape::Plane, {1.0F, 1.0F, 1.0F}}).ok());
    REQUIRE(scene.set_shape(lamp, ShapeComponent{Shape::Sphere, {0.0F, 0.0F, 0.0F}}).ok());
    CHECK(scene
              .set_local(lamp, {{-0.0F, 16777217.0F, std::numeric_limits<float>::max()},
                                axis_angle({1.0F, 2.0F, 3.0F}, 1.234F),
                                {std::numeric_limits<float>::denorm_min(), -1.0F, 0.0F}})
              .ok());
    return scene;
}

/// A file with one entity that has these additional fields.
std::string file_with(const std::string& fields) {
    return R"({"format": "nexforge-scene", "version": 1, "entities": [)"
           R"({"id": "000000000000000000000000000000aa", "name": "A")" +
           fields + "}]}";
}

std::string error_of(const std::string& text) {
    const auto scene = scene_from_text(text);
    return scene.ok() ? "no error" : scene.error().message;
}

bool contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("Saving, loading and saving again gives identical text") {
    const Scene scene = sample_scene();
    const auto first = scene_to_text(scene);
    REQUIRE(first.ok());
    const auto loaded = scene_from_text(first.value());
    REQUIRE(loaded.ok());
    CHECK(scene_to_text(loaded.value()).value() == first.value());

    CHECK(loaded.value().size() == scene.size());
    scene.visit([&](Entity entity, const Mat4&) {
        const Entity other = loaded.value().find(scene.id(entity));
        REQUIRE(other != Entity{});
        CHECK(loaded.value().name(other) == scene.name(entity));
        CHECK(loaded.value().local(other) == scene.local(entity));
        CHECK(loaded.value().shape(other) == scene.shape(entity));
    });
}

TEST_CASE("Every number survives exactly") {
    Scene scene;
    std::mt19937 random(2); // NOLINT: repeatable on purpose
    const auto number = [&random] {
        float value = std::numeric_limits<float>::infinity();
        while (!std::isfinite(value)) {
            value = std::bit_cast<float>(static_cast<std::uint32_t>(random()));
        }
        return value;
    };
    for (int i = 0; i < 20000; ++i) {
        const Entity entity = scene.create("n");
        REQUIRE(scene.set_local(entity, {{number(), number(), number()}, {}, {1, 1, 1}}).ok());
    }
    const auto loaded = scene_from_text(scene_to_text(scene).value());
    REQUIRE(loaded.ok());
    std::size_t different = 0;
    scene.visit([&](Entity entity, const Mat4&) {
        const Entity other = loaded.value().find(scene.id(entity));
        different += loaded.value().local(other) == scene.local(entity) ? 0U : 1U;
    });
    CHECK(different == 0);
}

TEST_CASE("An empty scene can be saved and loaded") {
    const auto text = scene_to_text(Scene{});
    REQUIRE(text.ok());
    const auto loaded = scene_from_text(text.value());
    REQUIRE(loaded.ok());
    CHECK(loaded.value().size() == 0);
    CHECK(scene_to_text(loaded.value()).value() == text.value());
}

TEST_CASE("Format version 1 stays readable") {
    // This file must never be edited: it stands for the files that users have.
    const auto scene =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_1.nfscene");
    REQUIRE(scene.ok());
    const Entity child = scene.value().find(*EntityId::parse("00000000000000020000000000000002"));
    REQUIRE(child != Entity{});
    CHECK(scene.value().name(child) == "Child");
    CHECK(scene.value().name(scene.value().parent(child)) == "Parent");
    CHECK(scene.value().local(child).position == Vec3{1.5F, -2.0F, 0.25F});
    CHECK(scene.value().shape(child)->shape == Shape::Sphere);
}

TEST_CASE("Fields with default values may be left out, and parents may come later") {
    const auto scene = scene_from_text(R"({"format": "nexforge-scene", "version": 1, "entities": [
        {"id": "000000000000000000000000000000bb", "name": "Child",
         "parent": "000000000000000000000000000000aa"},
        {"id": "000000000000000000000000000000aa", "name": "Parent"}]})");
    REQUIRE(scene.ok());
    const Entity child = scene.value().find({0, 0xBB});
    CHECK(scene.value().local(child) == Transform{});
    CHECK(scene.value().name(scene.value().parent(child)) == "Parent");
}

TEST_CASE("Errors say what is wrong and where") {
    CHECK(contains(error_of("{\n  \"format\": oops\n}"), "line 2"));
    CHECK(contains(error_of("[]"), "not a NEXFORGE scene"));
    CHECK(contains(error_of(R"({"format": "nexforge-scene", "version": 99})"), "newer version"));
    CHECK(contains(error_of(R"({"format": "nexforge-scene", "version": "1"})"), "version"));
    CHECK(contains(error_of(R"({"format": "nexforge-scene", "version": 1})"), "entities"));

    CHECK(error_of(file_with("")) == "no error");
    CHECK(contains(error_of(file_with(R"(, "colour": 1)")), "unknown field \"colour\""));
    CHECK(contains(error_of(file_with(R"(, "scale": [1, 2])")), "entities[0].scale"));
    CHECK(contains(error_of(file_with(R"(, "scale": [1, 2, "3"])")), "entities[0].scale"));
    CHECK(contains(error_of(file_with(R"(, "position": [1, 2, 1e39])")), "entities[0].position"));
    CHECK(contains(error_of(file_with(R"(, "rotation": [0, 0, 0, 0])")), "entities[0].rotation"));
    CHECK(contains(error_of(file_with(R"(, "shape": {"type": "cat"})")), "entities[0].shape.type"));
    CHECK(contains(error_of(file_with(R"(, "parent": "aa")")), "entities[0].parent"));
    CHECK(contains(error_of(file_with(R"(, "parent": "000000000000000000000000000000cc")")),
                   "does not exist"));
    CHECK(contains(error_of(file_with(R"(, "parent": "000000000000000000000000000000aa")")),
                   "leads back"));
    CHECK(contains(
        error_of(file_with(R"(}, {"id": "000000000000000000000000000000aa", "name": "B")")),
        "entities[1].id: is the same as that of entities[0]"));
    CHECK(contains(
        error_of(file_with(
            R"(, "parent": "000000000000000000000000000000bb"}, {"id": "000000000000000000000000000000bb", "name": "B", "parent": "000000000000000000000000000000aa")")),
        "leads back"));
}

TEST_CASE("Damaged files never crash, and what does load can be saved") {
    const std::string good = scene_to_text(sample_scene()).value();
    const auto check = [](const std::string& text) {
        if (const auto scene = scene_from_text(text); scene.ok()) {
            const auto again = scene_to_text(scene.value());
            REQUIRE(again.ok());
            REQUIRE(scene_from_text(again.value()).ok());
        } else {
            REQUIRE_FALSE(scene.error().message.empty());
        }
    };
    // Cut off at every length, as after a full disk. Only a missing final line
    // break is harmless.
    for (std::size_t size = 0; size + 1 < good.size(); ++size) {
        REQUIRE_FALSE(scene_from_text(good.substr(0, size)).ok());
    }
    // Random damage, the same on every run.
    std::mt19937 random(1); // NOLINT: repeatable on purpose
    const std::string interesting = "{}[]\",:0123456789-.eE\\untrue \n\xff\x01";
    for (int i = 0; i < 5000; ++i) {
        std::string text = good;
        const auto changes = 1 + random() % 4;
        for (unsigned c = 0; c < changes; ++c) {
            text[random() % text.size()] = interesting[random() % interesting.size()];
        }
        check(text);
    }
    check(std::string(1'000'000, '['));
    check(std::string("\0\0", 2));
}

TEST_CASE("Names that are not valid text are refused when saving") {
    Scene scene;
    (void)scene.create("bad \xff name");
    CHECK_FALSE(scene_to_text(scene).ok());
}

TEST_CASE("Scenes are saved to files, and a failed save keeps the old file") {
    const auto folder =
        std::filesystem::temp_directory_path() / u8"nexforge_\u0926\u0943\u0936\u094D\u092F";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directory(folder);
    const auto path = folder / "test.nfscene";

    Scene scene = sample_scene();
    REQUIRE(save_scene(scene, path).ok());
    (void)scene.create("More");
    REQUIRE(save_scene(scene, path).ok()); // Replaces the first one.
    const auto loaded = load_scene(path);
    REQUIRE(loaded.ok());
    CHECK(loaded.value().size() == scene.size());

    (void)scene.create("bad \xff name");
    CHECK_FALSE(save_scene(scene, path).ok());
    CHECK(load_scene(path).value().size() == loaded.value().size());
    // Nothing else is left behind.
    CHECK(std::distance(std::filesystem::directory_iterator(folder), {}) == 1);

    CHECK_FALSE(save_scene(Scene{}, folder / "missing" / "a.nfscene").ok());
    CHECK(load_scene(folder / "missing.nfscene").error().code == ErrorCode::NotFound);
    CHECK_FALSE(load_scene(folder).ok());
    std::filesystem::remove_all(folder);
}

TEST_CASE("Materials, lights and models are kept, and wrong values are refused") {
    Scene scene;
    Components all;
    all.shape = ShapeComponent{Shape::Sphere, {0.1F, 0.2F, 0.3F}, 0.7F, 0.15F, 2.5F};
    all.light = LightComponent{LightComponent::Type::Point, {1.0F, 0.5F, 0.0F}, 12.0F};
    all.shape->material = AssetId{5, 6};
    all.model = ModelComponent{AssetId{1, 2}, AssetId{7, 8}};
    all.body = BodyComponent{BodyComponent::Type::Moving, 2.5F, 0.25F, 0.75F};
    all.light->shadows = false;
    all.sky = SkyComponent{1.25F, 0.5F};
    all.clouds = CloudsComponent{0.3F, 1.5F, 800.0F, 900.0F, 7.0F, -30.0F, 0.25F};
    all.fog = FogComponent{{0.25F, 0.5F, 1.0F}, 0.02F, 12.0F};
    // One of each module, with each kind of value.
    all.particles.emplace().modules.clear();
    all.particles->enabled = false;
    for (const ModuleInfo& info : module_catalogue()) {
        ParticleModule module = make_module(info.type);
        module.enabled = info.type != ModuleType::Drag;
        module.choice = static_cast<std::uint8_t>(info.choices.empty() ? 0 : 1);
        for (std::size_t i = 0; i < info.inputs.size(); ++i) {
            const InputInfo& input = info.inputs[i];
            const Vec3 usual = input.usual;
            if (input.fixed) {
                continue;
            }
            if (i % 3 == 0) {
                module.inputs[i] = ModuleValue::from({{0.0F, usual}, {0.25F, usual}}, true);
            } else if (i % 3 == 1) {
                module.inputs[i] = ModuleValue::random(usual, usual);
            } else {
                module.inputs[i] = {};
                module.inputs[i].mode = ModuleValue::Mode::Formula;
                module.inputs[i].formula = "age * 2 + 1";
            }
        }
        all.particles->modules.push_back(module);
    }
    all.particles->find(ModuleType::Sprite)->picture = AssetId{3, 4};
    all.particles->find(ModuleType::SpawnFromOther)->source = "Rocket \"1\"";
    all.effect = EffectComponent{AssetId{9, 10}};
    all.water.emplace().endless = true;
    all.water->ripples = false;
    all.water->colour = {0.5F, 0.25F, 0.125F};
    for (const WaterNumber& number : water_numbers()) {
        (*all.water).*number.value =
            number.high * static_cast<float>(&number - water_numbers().data() + 1) / 64.0F;
    }
    const Entity entity = scene.create("Everything");
    REQUIRE(scene.set_components(entity, all).ok());
    const auto again = scene_from_text(scene_to_text(scene).value());
    REQUIRE(again.ok());
    CHECK(again.value().components(again.value().find(scene.id(entity))) == all);

    for (const auto& [field, place] :
         {std::pair{R"(, "shape": {"type": "cube", "metallic": 2})", "entities[0]"},
          std::pair{R"(, "shape": {"type": "cube", "roughness": "x"})", "shape.roughness"},
          std::pair{R"(, "shape": {"type": "cube", "glow": -1})", "entities[0]"},
          std::pair{R"(, "shape": {"type": "cube", "material": "x"})", "shape.material"},
          std::pair{R"(, "material": "00000000000000050000000000000006")", "material"},
          std::pair{R"(, "light": {"type": "disco"})", "light.type"},
          std::pair{R"(, "light": {"type": "point", "strength": -1})", "entities[0]"},
          std::pair{R"(, "light": {"type": "point", "strength": 1e99})", "light.strength"},
          std::pair{R"(, "body": {"type": "soft"})", "body.type"},
          std::pair{R"(, "body": {"type": "moving", "mass": 0})", "entities[0]"},
          std::pair{R"(, "body": {"type": "moving", "bounce": 2})", "entities[0]"},
          std::pair{R"(, "light": {"type": "moon", "shadows": 1})", "light.shadows"},
          std::pair{R"(, "sky": {"brightness": -1})", "entities[0]"},
          std::pair{R"(, "sky": {"colour": 1})", "colour"},
          std::pair{R"(, "clouds": {"coverage": 1.5})", "entities[0]"},
          std::pair{R"(, "clouds": {"thickness": 0})", "entities[0]"},
          std::pair{R"(, "clouds": {"wind": -1})", "entities[0]"},
          std::pair{R"(, "clouds": {"shadows": 2})", "entities[0]"},
          std::pair{R"(, "fog": {"height": 0})", "entities[0]"},
          std::pair{R"(, "fog": {"density": "much"})", "fog.density"},
          std::pair{R"(, "particles": {"rate": 1})", "particles.type"},
          std::pair{R"(, "particles": {"type": "glow", "rate": -1})", "particles.rate"},
          std::pair{R"(, "particles": {"type": "glow", "size": 1})", "size"},
          std::pair{R"(, "particles": {"type": "glow", "drag": []})", "particles.drag"},
          std::pair{R"(, "particles": {"type": "glow", "colour_end": [1]})",
                    "particles.colour_end"},
          std::pair{R"(, "particles": {"type": "glow", "area": [1, -1, 1]})", "entities[0]"},
          std::pair{R"(, "particles": {"type": "picture", "picture": "x"})", "particles.picture"},
          std::pair{R"(, "particles": {"type": "picture", "columns": 0})", "entities[0]"},
          std::pair{R"(, "particles": {"type": "glow", "enabled": 1})", "particles.enabled"},
          std::pair{R"(, "particles": 7)", "particles"},
          std::pair{R"(, "particles": {"modules": 7})", "particles.modules"},
          std::pair{R"(, "particles": {"modules": [{"type": "x"}]})", "modules[0].type"},
          std::pair{R"(, "particles": {"modules": [7]})", "modules[0].type"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "x": 1}]})", "\"x\""},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "drag": -1}]})", "entities[0]"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "drag": [1]}]})", "drag"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "drag": {"curve": []}}]})",
                    "drag.curve"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "drag": {"random": 1}}]})",
                    "drag.random"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag", "drag": {"formula": "1+"}}]})",
                    "entities[0]"},
          std::pair{R"(, "particles": {"modules": [{"type": "sprite", "choice": "x"}]})",
                    "modules[0].choice"},
          std::pair{R"(, "particles": {"modules": [{"type": "drag"}, {"type": "spawn_rate"}]})",
                    "entities[0]"},
          std::pair{R"(, "water": {"clarity": 0})", "entities[0]"},
          std::pair{R"(, "water": {"colour": [0, -1, 0]})", "entities[0]"},
          std::pair{R"(, "water": {"endless": 1})", "water.endless"},
          std::pair{R"(, "water": {"wet": true})", "wet"},
          std::pair{R"(, "water": 7)", "water"},
          std::pair{R"(, "effect": "fire")", "effect"},
          std::pair{R"(, "light": 4)", "light"},
          std::pair{R"(, "model": "rock.glb")", "model"}}) {
        CAPTURE(field);
        CHECK(contains(error_of(file_with(field)), place));
    }
}

TEST_CASE("Format version 2 stays readable") {
    const auto scene =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_2.nfscene");
    REQUIRE(scene.ok());
    CHECK(scene.value().size() == 3);
    int shapes = 0;
    int lights = 0;
    int models = 0;
    scene.value().visit([&](Entity entity, const Mat4&) {
        const Components& c = scene.value().components(entity);
        shapes += c.shape && c.shape->metallic == 1.0F && c.shape->glow == 0.5F ? 1 : 0;
        lights += c.light && c.light->strength == 1.5F ? 1 : 0;
        models += c.model ? 1 : 0;
    });
    CHECK(shapes == 1);
    CHECK(lights == 1);
    CHECK(models == 1);
}

TEST_CASE("Format version 5 stays readable") {
    const auto loaded =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_5.nfscene");
    REQUIRE(loaded.ok());
    const Scene& scene = loaded.value();
    REQUIRE(scene.children({}).size() == 2);
    const Entity sky = scene.children({})[0];
    CHECK(scene.components(sky).sky == SkyComponent{1.5F, 0.5F});
    REQUIRE(scene.children(sky).size() == 1);
    CHECK(scene.components(scene.children(sky)[0]).light ==
          LightComponent{LightComponent::Type::Moon, {0.5F, 0.75F, 1.0F}, 0.5F, false});
    const Components& weather = scene.components(scene.children({})[1]);
    CHECK(weather.clouds == CloudsComponent{0.25F, 2.0F, 900.0F, 700.0F, 12.0F, -45.0F});
    CHECK(weather.fog == FogComponent{{1.0F, 0.5F, 0.25F}, 0.01F, 20.0F});
}

TEST_CASE("Format version 6 stays readable") {
    const auto loaded =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_6.nfscene");
    REQUIRE(loaded.ok());
    const Scene& scene = loaded.value();
    REQUIRE(scene.children({}).size() == 2);
    CHECK(scene.components(scene.children({})[1]).clouds ==
          CloudsComponent{0.25F, 2.0F, 900.0F, 700.0F, 12.0F, -45.0F, 0.75F});
}

TEST_CASE("Modeled shapes are kept exactly, and damaged ones are refused") {
    Scene scene;
    const Entity entity = scene.create("Ring");
    Components components;
    ShapeComponent& shape = components.shape.emplace();
    shape.shape = Shape::Custom;
    shape.mesh = MeshRef(geometry::poly_ring());
    shape.smooth = true;
    shape.rounding = 2;
    REQUIRE(scene.set_components(entity, components).ok());
    const auto text = scene_to_text(scene).value();
    const auto again = scene_from_text(text);
    REQUIRE(again.ok());
    CHECK(again.value().components(again.value().find(scene.id(entity))) == components);
    // No line is so long that Git cannot show a change in it.
    std::size_t longest = 0;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t to = std::min(text.find('\n', from), text.size());
        longest = std::max(longest, to - from);
        from = to + 1;
    }
    CHECK(longest < 400);

    const std::string fine = R"("points": [[0,0,0],[1,0,0],[0,1,0]], "faces": [[0,1,2]])";
    CHECK(
        scene_from_text(file_with(R"(, "shape": {"type": "mesh", "mesh": {)" + fine + "}}")).ok());
    for (const auto& [mesh, place] :
         {std::pair{R"("points": [[0,0,0],[1,0,0],[0,1,0]], "faces": [[0,1,3]])", "faces[0]"},
          std::pair{R"("points": [[0,0,0],[1,0,0],[0,1,0]], "faces": [[0,1,-1]])", "faces[0]"},
          std::pair{R"("points": [[0,0,0],[1,0,0],[0,1,0]], "faces": [[0,1]])", "entities[0]"},
          std::pair{R"("points": [[0,0,0],[1,0,0],[0,1,0]], "faces": [])", "entities[0]"},
          std::pair{R"("points": [[0,0],[1,0,0],[0,1,0]], "faces": [[0,1,2]])", "points[0]"},
          std::pair{R"("points": [[0,0,0],[1e99,0,0],[0,1,0]], "faces": [[0,1,2]])", "entities[0]"},
          std::pair{R"("points": 7, "faces": [[0,1,2]])", "mesh"},
          std::pair{R"("faces": [[0,1,2]])", "mesh"}}) {
        CAPTURE(mesh);
        CHECK(contains(error_of(file_with(std::string(R"(, "shape": {"type": "mesh", "mesh": {)") +
                                          mesh + "}}")),
                       place));
    }
    CHECK(contains(error_of(file_with(R"(, "shape": {"type": "mesh"})")), "entities[0]"));
    CHECK(contains(error_of(file_with(R"(, "shape": {"type": "mesh", "rounding": 9, "mesh": {)" +
                                      fine + "}}")),
                   "rounding"));
}

TEST_CASE("Format version 7 stays readable") {
    const auto loaded =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_7.nfscene");
    REQUIRE(loaded.ok());
    const auto& shape = loaded.value().shape(loaded.value().children({})[0]);
    REQUIRE(shape.has_value());
    CHECK(shape->shape == Shape::Custom);
    CHECK(shape->rounding == 1);
    CHECK(shape->mesh->points.size() == 5);
    CHECK(shape->mesh->faces.size() == 5);
}

TEST_CASE("Format version 3 stays readable") {
    const auto scene =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_3.nfscene");
    REQUIRE(scene.ok());
    REQUIRE(scene.value().size() == 2);
    const auto& body = scene.value().components(scene.value().children({})[1]).body;
    CHECK(body == BodyComponent{BodyComponent::Type::Moving, 5.0F, 0.25F, 0.5F});
}

TEST_CASE("Every effect survives saving and loading, and files of version 8 stay readable") {
    for (const Effect effect : all_effects) {
        CAPTURE(name_of(effect));
        Scene scene;
        const Entity group = add_effect(scene, effect, {1, 2, 3});
        CHECK(scene.name(group) == name_of(effect));
        CHECK(!scene.children(group).empty());
        const std::string text = scene_to_text(scene).value();
        const auto again = scene_from_text(text);
        REQUIRE(again.ok());
        CHECK(scene_to_text(again.value()).value() == text);
    }
    const auto old =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_8.nfscene");
    REQUIRE(old.ok());
    std::size_t smoke = 0;
    old.value().visit([&](Entity entity, const Mat4&) {
        if (const auto& particles = old.value().components(entity).particles) {
            ++smoke;
            using T = ModuleType;
            CHECK(particles->find(T::Sprite)->choice == 1); // Smoke.
            CHECK(particles->number(T::SpawnRate, 0) == 25.0F);
            CHECK(particles->number(T::Gravity, 0) == -0.5F);
            CHECK(particles->find(T::ColourOverLife)->inputs[0].at(1.0F) ==
                  Vec3{0.25F, 0.5F, 0.75F});
            CHECK(particles->find(T::EmitterState)->choice == 1); // Once.
            CHECK(particles->find(T::Drag) == nullptr);           // Left out.
        }
    });
    CHECK(smoke == 1);
}

TEST_CASE("Files of version 9 stay readable") {
    const auto old =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_9.nfscene");
    REQUIRE(old.ok());
    const Entity root = old.value().children({}).front();
    CHECK(check_effect(old.value()).ok());
    const auto emitters = emitters_in(old.value(), root);
    REQUIRE(emitters.size() == 1);
    const ParticlesComponent particles = *old.value().components(emitters[0]).particles;
    using T = ModuleType;
    const ParticleModule& sprite = *particles.find(T::Sprite);
    CHECK(sprite.choice == 5); // Picture.
    CHECK(sprite.picture.has_value());
    CHECK(sprite.inputs[3].value.x == 4.0F); // Columns.
    CHECK(sprite.inputs[4].value.x == 2.0F);
    CHECK(particles.find(T::Spin)->inputs[0].other.x == 90.0F);
    CHECK_FALSE(particles.enabled);
}

TEST_CASE("Files of version 10 stay readable") {
    const auto old =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_10.nfscene");
    REQUIRE(old.ok());
    const auto entities = old.value().children({});
    REQUIRE(entities.size() == 2);
    CHECK(old.value().components(entities[0]).shape->material == AssetId{5, 6});
    CHECK(old.value().components(entities[1]).model->material == AssetId{7, 8});
}

TEST_CASE("An effect is found from each of its parts") {
    Scene scene;
    const Entity props = scene.create("Props");
    const Entity fire = add_effect(scene, Effect::Fire, {});
    REQUIRE(scene.set_parent(fire, props, ReparentMode::KeepLocal).ok());
    CHECK(emitters_in(scene, fire).size() == 3); // Not the light.
    for (const Entity part : scene.children(fire)) {
        CHECK(effect_around(scene, part) == fire);
    }
    CHECK(effect_around(scene, fire) == fire);
    CHECK(effect_around(scene, props) == Entity{});
    CHECK(effect_around(scene, {}) == Entity{});
    // An emitter without a group is an effect as well.
    const Entity alone = scene.create("Alone");
    Components components;
    components.particles.emplace();
    REQUIRE(scene.set_components(alone, components).ok());
    CHECK(effect_around(scene, alone) == alone);
    CHECK_FALSE(check_effect(scene).ok()); // Two at the top level.
    CHECK(emitters_of(Effect::Explosion).size() == 4);
}
