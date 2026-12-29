// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene_physics/scene_player.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <limits>

using namespace nf;
using namespace nf::scene;

namespace {

Transform at(Vec3 position) { return {position, {}, {1.0F, 1.0F, 1.0F}}; }

AnimationComponent path(std::initializer_list<std::pair<float, Vec3>> keys,
                        Easing easing = Easing::Linear) {
    AnimationComponent animation;
    for (const auto& [time, position] : keys) {
        animation.set_key(Channel::Position, time, at(position), easing);
    }
    return animation;
}

float x_at(const AnimationComponent& animation, float time) {
    return animation.sample({}, time).position.x;
}

} // namespace

TEST_CASE("Values go from key to key with their easing") {
    AnimationComponent a = path({{3.0F, {10.0F, 0, 0}}, {1.0F, {0, 0, 0}}, {4.0F, {0, 0, 0}}});
    CHECK(a.times(Channel::Position) == std::vector{1.0F, 3.0F, 4.0F}); // In order.
    CHECK(x_at(a, 0.0F) == 0.0F);
    CHECK(x_at(a, 1.5F) == doctest::Approx(2.5));
    CHECK(x_at(a, 3.0F) == 10.0F);
    CHECK(x_at(a, 3.5F) == doctest::Approx(5.0));
    CHECK(x_at(a, 99.0F) == 0.0F);

    a.set_key(Channel::Position, 1.0F, at({}), Easing::Smooth);
    CHECK(x_at(a, 1.2F) < 1.0F * 0.5F); // Starts gently,
    CHECK(x_at(a, 2.0F) == doctest::Approx(5.0));
    CHECK(x_at(a, 2.8F) > 9.5F); // and stops gently.
    a.set_key(Channel::Position, 1.0F, at({}), Easing::Hold);
    CHECK(x_at(a, 2.99F) == 0.0F);
    CHECK(x_at(a, 3.0F) == 10.0F);

    // Setting a key again keeps its easing.
    a.set_key(Channel::Position, 1.0F, at({4.0F, 0, 0}));
    CHECK(a.easing(Channel::Position, 1.0F) == Easing::Hold);
    CHECK(a.times(Channel::Position).size() == 3);
    a.remove_key(Channel::Position, 3.0F);
    CHECK(a.times(Channel::Position) == std::vector{1.0F, 4.0F});
    CHECK_FALSE(a.easing(Channel::Position, 3.0F).has_value());

    // Channels without keys come from the rest.
    const Transform rest{{1, 2, 3}, axis_angle({0, 1, 0}, 1.0F), {2, 2, 2}};
    CHECK(a.sample(rest, 4.0F).scale == rest.scale);
    CHECK(a.sample(rest, 4.0F).rotation == rest.rotation);
}

TEST_CASE("Rotations turn evenly, the short way round") {
    AnimationComponent a;
    const auto turned = [](float degrees) {
        return Transform{{}, axis_angle({0, 1, 0}, radians(degrees)), {1, 1, 1}};
    };
    a.set_key(Channel::Rotation, 0.0F, turned(10.0F), Easing::Linear);
    a.set_key(Channel::Rotation, 1.0F, turned(350.0F), Easing::Linear); // 20 degrees back.
    a.set_key(Channel::Rotation, 2.0F, turned(170.0F), Easing::Linear); // 180 degrees.
    const auto angle = [&](float time) {
        const Vec3 x = transform_direction(rotation(a.sample({}, time).rotation), {1, 0, 0});
        return std::atan2(-x.z, x.x) / radians(1.0F);
    };
    CHECK(angle(0.25F) == doctest::Approx(5.0));
    CHECK(std::abs(angle(0.5F)) < 0.01F);
    CHECK(angle(0.75F) == doctest::Approx(-5.0));
    for (int i = 0; i <= 200; ++i) {
        CHECK(a.sample({}, static_cast<float>(i) * 0.01F).valid());
    }
}

TEST_CASE("A timeline repeats or stops, and refuses strange lengths") {
    const Timeline loop{2.0F, true};
    CHECK(loop.at(0.5) == 0.5F);
    CHECK(loop.at(2.5) == 0.5F);
    CHECK(loop.at(2000001.5) == doctest::Approx(1.5));
    CHECK(Timeline{2.0F, false}.at(9.0) == 2.0F);
    Scene scene;
    for (const float bad : {0.0F, -1.0F, 1.0e9F, std::numeric_limits<float>::quiet_NaN()}) {
        CHECK_FALSE(scene.set_timeline({bad, true}).ok());
    }
    CHECK(scene.timeline() == Timeline{});
}

TEST_CASE("Animations are kept in files, and damaged ones refused") {
    Scene scene;
    const Entity entity = scene.create("Bird");
    Components components;
    components.animation = path({{0.0F, {}}, {1.25F, {1, 2, 3}}}, Easing::Hold);
    components.animation->set_key(Channel::Rotation, 0.5F,
                                  {{}, axis_angle({1, 0, 0}, 1.0F), {1, 1, 1}});
    components.animation->set_key(Channel::Scale, 2.0F, {{}, {}, {2, 2, 2}}, Easing::Linear);
    REQUIRE(scene.set_components(entity, components).ok());
    REQUIRE(scene.set_timeline({7.5F, false}).ok());
    const auto again = scene_from_text(scene_to_text(scene).value());
    REQUIRE_MESSAGE(again.ok(), (again.ok() ? "" : again.error().message));
    CHECK(again.value().components(again.value().find(scene.id(entity))) == components);
    CHECK(again.value().timeline() == Timeline{7.5F, false});

    const auto error = [](std::string_view animation, std::string_view timeline = "") {
        const auto read = scene_from_text(
            std::format(R"({{"format":"nexforge-scene","version":4,{}"entities":[{{)"
                        R"("id":"00000000000000000000000000000001","name":"A","animation":{}}}]}})",
                        timeline, animation));
        return read ? std::string("no error") : read.error().message;
    };
    CHECK(error("{}") == "no error");
    for (const char* bad :
         {"[]", "3", R"({"colour":[]})", R"({"position":3})", R"({"position":[1]})",
          R"({"position":[{"time":0}]})", R"({"position":[{"time":-1,"value":[0,0,0]}]})",
          R"({"position":[{"time":0,"value":[0,0]}]})",
          R"({"position":[{"time":1e99,"value":[0,0,0]}]})",
          R"({"position":[{"time":1,"value":[0,0,0]},{"time":1,"value":[0,0,0]}]})",
          R"({"position":[{"time":1,"value":[0,0,0],"easing":"wild"}]})",
          R"({"rotation":[{"time":1,"value":[0,0,0,0]}]})"}) {
        CAPTURE(bad);
        CHECK(error(bad) != "no error");
    }
    CHECK(error("{}", R"("timeline":{"length":0},)").find("timeline") != std::string::npos);
    CHECK(error("{}", R"("timeline":{"loop":1},)").find("timeline") != std::string::npos);
}

TEST_CASE("Format version 4 stays readable") {
    const auto scene =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_4.nfscene");
    REQUIRE(scene.ok());
    CHECK(scene.value().timeline() == Timeline{4.0F, true});
    const auto& animation = scene.value().components(scene.value().children({})[0]).animation;
    REQUIRE(animation.has_value());
    CHECK(animation->sample({}, 2.0F).position == Vec3{0.0F, 3.0F, 0.0F});
    CHECK(animation->easing(Channel::Position, 2.0F) == Easing::Linear);
}

TEST_CASE("Playing moves animated things, which carry and push others") {
    Scene scene;
    const auto add = [&](Vec3 position, Vec3 scale, std::optional<BodyComponent::Type> body,
                         std::optional<AnimationComponent> animation, Entity parent = {}) {
        const Entity entity = scene.create("Thing", parent);
        Components components;
        components.shape = ShapeComponent{};
        if (body) {
            components.body = BodyComponent{*body};
        }
        components.animation = std::move(animation);
        REQUIRE(scene.set_components(entity, components).ok());
        REQUIRE(scene.set_local(entity, {position, {}, scale}).ok());
        return entity;
    };
    REQUIRE(scene.set_timeline({4.0F, false}).ok());
    using Type = BodyComponent::Type;
    // A lift that goes up 3 m, with a box on it.
    const Entity lift = add({}, {2, 1, 2}, Type::Fixed, path({{1, {0, 0, 0}}, {3, {0, 3, 0}}}));
    const Entity box = add({0, 1, 0}, {1, 1, 1}, Type::Moving, std::nullopt);
    // An arm that is only solid through its animated parent, and pushes a box on a table.
    (void)add({20, -0.5F, 0}, {20, 1, 5}, Type::Fixed, std::nullopt);
    const Entity cart = scene.create("Cart");
    Components moving_cart;
    moving_cart.animation = path({{0, {12, 0.5F, 0}}, {4, {18, 0.5F, 0}}});
    REQUIRE(scene.set_components(cart, moving_cart).ok());
    const Entity arm = add({}, {1, 1, 1}, Type::Fixed, std::nullopt, cart);
    const Entity pushed = add({14, 0.5F, 0}, {1, 1, 1}, Type::Moving, std::nullopt);
    // Physics wins over an animation.
    const Entity both =
        add({50, 100, 0}, {1, 1, 1}, Type::Moving, path({{0, {50, 100, 0}}, {4, {50, 200, 0}}}));
    // Not solid at all, but animated.
    const Entity ghost = add({}, {1, 1, 1}, std::nullopt, path({{0, {}}, {4, {0, 0, 40}}}));

    const std::string before = scene_to_text(scene).value();
    const auto player = ScenePlayer::create(scene, nullptr).value();
    CHECK(player->warnings().size() == 1);
    const auto place = [&](Entity e) {
        return transform_point(player->scene().world_matrix(e), {});
    };
    for (int i = 0; i < 120; ++i) {
        player->step();
    }
    CHECK(place(lift).y == doctest::Approx(1.5F).epsilon(0.01));
    CHECK(place(box).y == doctest::Approx(2.5F).epsilon(0.02));
    CHECK(place(ghost).z == doctest::Approx(20.0F).epsilon(0.01));
    for (int i = 0; i < 180; ++i) {
        player->step();
    }
    CHECK(place(lift).y == doctest::Approx(3.0F));
    CHECK(place(box).y == doctest::Approx(4.0F).epsilon(0.01));
    CHECK(place(arm).x == doctest::Approx(18.0F));
    CHECK(place(pushed).x > 18.95F);
    CHECK(place(both).y < 0.0F);
    CHECK(scene_to_text(scene).value() == before);
}

TEST_CASE("Going back to the start of the timeline hits nothing") {
    Scene scene;
    REQUIRE(scene.set_timeline({1.0F, true}).ok());
    const Entity bar = scene.create("Bar");
    Components components;
    components.shape = ShapeComponent{};
    components.body = BodyComponent{};
    components.animation = path({{0.0F, {-10, 0, 0}}, {1.0F, {10, 0, 0}}});
    REQUIRE(scene.set_components(bar, components).ok());
    // High above the way of the bar, falling through it just when it jumps back.
    const Entity ball = scene.create("Ball");
    components.animation.reset();
    components.body = BodyComponent{BodyComponent::Type::Moving};
    REQUIRE(scene.set_components(ball, components).ok());
    REQUIRE(scene.set_local(ball, at({0.0F, 5.0F, 3.0F})).ok());
    const Entity bystander = scene.create("Bystander");
    components.body = BodyComponent{BodyComponent::Type::Moving};
    REQUIRE(scene.set_components(bystander, components).ok());
    REQUIRE(scene.set_local(bystander, at({0.0F, 5.0F, 0.0F})).ok());
    const auto player = ScenePlayer::create(scene, nullptr).value();
    float fastest = 0.0F;
    Vec3 last = player->scene().local(bystander).position;
    for (int i = 0; i < 90; ++i) {
        player->step();
        const Vec3 now = player->scene().local(bystander).position;
        fastest = std::max(fastest, std::abs(now.x - last.x) * 60.0F);
        last = now;
    }
    // At t = 1 it is at y = 0.1, right on the straight way from 10 back to -10.
    CHECK(fastest < 25.0F);
}
