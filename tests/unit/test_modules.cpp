// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/formula.hpp"
#include "nexforge/scene/particles.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <random>
#include <set>
#include <string>

using namespace nf;
using namespace nf::scene;
using doctest::Approx;

namespace {

float result_of(const char* text, const FormulaValues& values = {}) {
    const auto steps = compile_formula(text, 1);
    if (!steps) {
        FAIL(text, ": ", steps.error().message);
    }
    return run_formula(steps.value(), values).x;
}

} // namespace

TEST_CASE("Formulas follow the rules of mathematics") {
    CHECK(result_of("1 + 2 * 3") == 7.0F);
    CHECK(result_of("(1 + 2) * 3") == 9.0F);
    CHECK(result_of("10 - 4 - 3") == 3.0F);
    CHECK(result_of("-2 ^ 2") == -4.0F);
    CHECK(result_of("2 ^ -1") == 0.5F);
    CHECK(result_of("7 % 4") == 3.0F);
    CHECK(result_of("-1 % 4") == 3.0F);
    CHECK(result_of("SIN(pi / 2)") == Approx(1.0F));
    CHECK(result_of("clamp(5, 0, 2) + mix(0, 10, 0.25)") == 4.5F);
    CHECK(result_of("1 < 2") == 1.0F);
    CHECK(result_of("1 > 2") == 0.0F);
    CHECK(result_of(".5*2") == 1.0F);
    // Whatever somebody writes, the result is a number.
    CHECK(result_of("1 / 0") == 0.0F);
    CHECK(result_of("exp(1000)") == 1e6F);
    CHECK(result_of("sqrt(-1)") == 0.0F);
    FormulaValues values{};
    for (std::size_t i = 0; i < formula_variables().size(); ++i) {
        values.at(i) = static_cast<float>(i) + 1.0F;
        CHECK(result_of(formula_variables()[i].name, values) == static_cast<float>(i) + 1.0F);
    }
    const auto three = compile_formula("1, 2, 3", 3);
    REQUIRE(three.ok());
    CHECK(run_formula(three.value(), {}) == Vec3{1, 2, 3});
    CHECK(run_formula(compile_formula("4", 3).value(), {}) == Vec3{4, 4, 4});
}

TEST_CASE("Mistakes in formulas are explained") {
    for (const char* text : {"", "1 +", "(1", "sin 3", "sin()", "min(1)", "1 2", "hello", "1,2",
                             "$", "1..2", "min(1,2,3)"}) {
        CAPTURE(text);
        const auto steps = compile_formula(text, 1);
        REQUIRE_FALSE(steps.ok());
        CHECK(steps.error().message.size() > 5);
    }
    CHECK_FALSE(compile_formula("1, 2", 3).ok());
    CHECK_FALSE(compile_formula("1, 2, 3, 4", 3).ok());
    // Nobody can make the program run out of memory with them.
    CHECK_FALSE(compile_formula(std::string(5000, '('), 1).ok());
    CHECK_FALSE(compile_formula(std::string(5000, '-') + "1", 1).ok());
    std::string deep = "1";
    for (int i = 0; i < 30; ++i) {
        deep = "1+(" + deep + ")";
    }
    CHECK_FALSE(compile_formula(deep, 1).ok());
}

TEST_CASE("Random text is never more than a mistake") {
    std::mt19937 random(3);
    const std::string letters = "0123456789.+-*/^%(),<> agelifsnmx";
    int fine = 0;
    for (int i = 0; i < 40000; ++i) {
        std::string text;
        for (std::size_t k = random() % 9 + 1; k > 0; --k) {
            text += letters[random() % letters.size()];
        }
        if (const auto steps = compile_formula(text, 1)) {
            ++fine;
            const Vec3 result = run_formula(steps.value(), {1, 0.5F, 2});
            REQUIRE(is_finite(result));
        }
    }
    CHECK(fine > 300);
}

TEST_CASE("Every module is described, and valid as it is added") {
    std::set<std::string> keys;
    for (const ModuleInfo& info : module_catalogue()) {
        CAPTURE(info.key);
        CHECK(keys.insert(info.key).second);
        CHECK(std::string(info.help).size() > 5);
        CHECK(info.inputs.size() <= (info.group == ModuleGroup::Render ? 8 : 4));
        CHECK(&info_of(info.type) == &info);
        ParticlesComponent particles;
        particles.modules = {make_module(info.type)};
        CHECK(particles.check().ok());
        for (const InputInfo& input : info.inputs) {
            CHECK(std::string(input.help).size() > 3);
        }
    }
    CHECK(ParticlesComponent{}.check().ok());
    for (const Effect effect : all_effects) {
        for (const EffectEmitter& emitter : emitters_of(effect)) {
            CAPTURE(emitter.name);
            CHECK(emitter.particles.check().ok());
        }
    }
}

TEST_CASE("Modules go to the end of their group, and wrong ones are refused") {
    ParticlesComponent particles;
    particles.modules.clear();
    particles.add(make_module(ModuleType::Sprite));
    particles.add(make_module(ModuleType::Initialize));
    particles.add(make_module(ModuleType::Drag));
    particles.add(make_module(ModuleType::SpawnRate));
    particles.add(make_module(ModuleType::Gravity));
    REQUIRE(particles.modules.size() == 5);
    CHECK(particles.modules[0].type == ModuleType::SpawnRate);
    CHECK(particles.modules[1].type == ModuleType::Initialize);
    CHECK(particles.modules[2].type == ModuleType::Drag);
    CHECK(particles.modules[3].type == ModuleType::Gravity);
    CHECK(particles.check().ok());
    const ParticlesComponent good = particles;

    std::swap(particles.modules[0], particles.modules[4]);
    CHECK_FALSE(particles.check().ok());
    particles = good;
    particles.add(make_module(ModuleType::Initialize));
    CHECK_FALSE(particles.check().ok()); // Only one.
    particles = good;
    particles.modules[0].inputs[0] = ModuleValue::random(1.0F, 2.0F);
    CHECK_FALSE(particles.check().ok()); // The same for all particles.
    particles = good;
    particles.modules[2].inputs[0].formula = "1 +";
    particles.modules[2].inputs[0].mode = ModuleValue::Mode::Formula;
    CHECK_FALSE(particles.check().ok());
    particles.modules[2].inputs[0] = ModuleValue::from({{0.5F, {}}, {0.2F, {}}});
    CHECK_FALSE(particles.check().ok());
}

TEST_CASE("Curves go through their points") {
    const auto flat = [](float y) { return Vec3{y, y, y}; };
    ModuleValue curve = ModuleValue::from({{0.2F, flat(1)}, {0.6F, flat(3)}, {1.0F, flat(0)}});
    CHECK(curve.at(0.0F).x == 1.0F);
    CHECK(curve.at(0.2F).x == 1.0F);
    CHECK(curve.at(0.3F).x == Approx(1.5F));
    CHECK(curve.at(0.6F).x == Approx(3.0F));
    CHECK(curve.at(1.0F).x == 0.0F);
    curve.smooth = true;
    CHECK(curve.at(0.3F).x < 1.4F); // Begins slowly.
    CHECK(curve.at(0.4F).x == Approx(2.0F));
}

TEST_CASE("Format version 13 stays readable") {
    const auto loaded =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_13.nfscene");
    REQUIRE(loaded.ok());
    const Scene& scene = loaded.value();
    const Entity group = scene.children({})[0];
    const auto& rockets = scene.components(scene.children(group)[0]).particles;
    REQUIRE(rockets.has_value());
    CHECK(rockets->enabled);
    REQUIRE(rockets->modules.size() == 6);
    CHECK(rockets->number(ModuleType::SpawnRate, 0) == 2.0F);
    const ParticleModule& begin = rockets->modules[1];
    CHECK(begin.inputs[0] == ModuleValue::random(1.0F, 1.5F));
    CHECK(begin.inputs[1].value.x == 0.15F); // Left out.
    CHECK(begin.inputs[2] == ModuleValue::constant({1.0F, 0.5F, 0.25F}));
    CHECK_FALSE(rockets->modules[3].enabled);
    CHECK(rockets->modules[4].inputs[0] ==
          ModuleValue::from({{0.0F, {1, 1, 1}}, {0.5F, {2, 2, 2}}, {1.0F, {}}}, true));
    const auto& stars = scene.components(scene.children(group)[1]).particles;
    REQUIRE(stars.has_value());
    CHECK_FALSE(stars->enabled);
    CHECK(stars->modules[0].source == "Rockets");
    CHECK(stars->modules[1].choice == 2);
    CHECK(stars->modules[1].inputs[0].formula == "cos(age), 0, sin(age)");
    CHECK(stars->modules[2].choice == picture_look);
    CHECK(stars->modules[2].picture.has_value());
    CHECK(scene.components(scene.children({})[1]).effect.has_value());
}

TEST_CASE("All modules are described") {
    const auto text = read_file(
        std::filesystem::path(NEXFORGE_SOURCE_DIR) / "docs/nex-particles.md", 1024 * 1024);
    REQUIRE(text.ok());
    for (const ModuleInfo& module : module_catalogue()) {
        CAPTURE(std::string(module.key));
        CHECK(text.value().find(std::string("`") + module.key + "`") != std::string::npos);
        for (const InputInfo& input : module.inputs) {
            CAPTURE(std::string(input.key));
            CHECK(text.value().find(std::string("`") + input.key + "`") != std::string::npos);
        }
    }
    for (const auto& names : {formula_variables(), formula_functions()}) {
        for (const FormulaName& name : names) {
            CAPTURE(std::string(name.name));
            CHECK(text.value().find(std::string("`") + name.name) != std::string::npos);
        }
    }
}
