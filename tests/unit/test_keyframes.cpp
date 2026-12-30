// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/keyframes.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <random>

using namespace nf;
using editor::Document;
using editor::KeyRef;
using scene::Channel;
using scene::EntityId;
using scene::Transform;

namespace {

const std::vector all(scene::all_channels.begin(), scene::all_channels.end());

EntityId cube_of(const Document& document) {
    EntityId id;
    document.scene().visit([&](scene::Entity e, const Mat4&) {
        id = document.scene().name(e) == "Cube" ? document.scene().id(e) : id;
    });
    return id;
}

const Transform& local(const Document& document, EntityId id) {
    return document.scene().local(document.scene().find(id));
}

std::vector<float> times(const Document& document, EntityId id, Channel channel) {
    const auto& animation = document.scene().components(document.scene().find(id)).animation;
    return animation ? animation->times(channel) : std::vector<float>();
}

Transform at(Vec3 position) { return {position, {}, {1.0F, 1.0F, 1.0F}}; }

std::string text(const Document& document) {
    return scene::scene_to_text(document.scene_to_save()).value();
}

} // namespace

TEST_CASE("Moving an animated thing sets a key, and everything can be undone") {
    Document document;
    const EntityId cube = cube_of(document);
    const std::string start = text(document);
    REQUIRE(document.set_transform(cube, at({1, 0, 0})).ok()); // Not animated yet.
    CHECK(times(document, cube, Channel::Position).empty());
    document.end_gesture();
    const std::string plain = text(document);

    REQUIRE(document.add_keys({cube}, {Channel::Position}).ok());
    document.end_gesture();
    document.set_time(2.0F);
    CHECK(local(document, cube).position == Vec3{1, 0, 0});
    REQUIRE(document.set_transform(cube, at({5, 0, 0})).ok());
    document.end_gesture();
    CHECK(times(document, cube, Channel::Position) == std::vector{0.0F, 2.0F});
    CHECK(times(document, cube, Channel::Rotation).empty());
    document.set_time(1.0F);
    CHECK(local(document, cube).position.x == doctest::Approx(3.0));

    // What has no keys changes for all times.
    Transform turned = local(document, cube);
    turned.scale = {2, 2, 2};
    REQUIRE(document.set_transform(cube, turned).ok());
    document.end_gesture();
    CHECK(times(document, cube, Channel::Position).size() == 2);
    document.set_time(0.0F);
    CHECK(local(document, cube).scale == Vec3{2, 2, 2});
    CHECK(local(document, cube).position == Vec3{1, 0, 0});

    // Undo at other places on the timeline than where the changes were made.
    document.set_time(1.5F);
    document.undo(); // Scale.
    CHECK(local(document, cube).scale == Vec3{1, 1, 1});
    CHECK(local(document, cube).position.x > 3.0F);
    document.undo(); // Second key.
    CHECK(local(document, cube).position == Vec3{1, 0, 0});
    document.undo(); // First key.
    CHECK(text(document) == plain);
    document.undo();
    CHECK(text(document) == start);
    for (int i = 0; i < 4; ++i) {
        document.redo();
    }
    document.set_time(2.0F);
    CHECK(local(document, cube).position == Vec3{5, 0, 0});
    CHECK(local(document, cube).scale == Vec3{2, 2, 2});
}

TEST_CASE("The playhead is not a change, and files always show the beginning") {
    Document document;
    const EntityId cube = cube_of(document);
    REQUIRE(document.add_keys({cube}, all).ok());
    document.set_time(3.0F);
    REQUIRE(document.set_transform(cube, at({0, 9, 0})).ok());
    const auto file = std::filesystem::temp_directory_path() / "nexforge_keys.nfscene";
    REQUIRE(document.save(file).ok());
    const std::string saved = text(document);
    document.set_time(1.0F);
    CHECK_FALSE(document.has_unsaved_changes());
    CHECK(text(document) == saved);
    CHECK(local(document, cube).position.y > 0.6F);
    const auto opened = Document::open(file);
    CHECK(text(opened.value()) == saved);
    CHECK(opened.value().time() == 0.0F);
    CHECK(local(opened.value(), cube).position.y == 0.5F);
    std::filesystem::remove(file);

    document.set_time(99.0F);
    CHECK(document.time() == 5.0F);
    REQUIRE(document.set_timeline({2.0F, false}).ok());
    CHECK(document.time() == 2.0F);
    CHECK_FALSE(document.set_timeline({0.0F, false}).ok());
    document.undo();
    CHECK(document.scene().timeline() == scene::Timeline{});
}

TEST_CASE("Keys are moved, eased and removed together") {
    Document document;
    const EntityId cube = cube_of(document);
    scene::AnimationComponent animation;
    for (const float time : {0.0F, 1.0F, 2.0F, 3.0F}) {
        animation.set_key(Channel::Position, time, at({time, 0, 0}));
    }
    animation.set_key(Channel::Position, 1.0F, at({1, 0, 0}), scene::Easing::Hold);
    animation.set_key(Channel::Scale, 1.0F, at({}));
    REQUIRE(document.set_animations({{cube, animation}}, "Add").ok());
    document.end_gesture();

    const std::vector<KeyRef> keys{{cube, Channel::Position, 1.0F}, {cube, Channel::Scale, 1.0F}};
    const auto moved = editor::move_keys(document.scene(), keys, 1.5F);
    REQUIRE(document.set_animations(moved.changes, "Move keys").ok());
    CHECK(times(document, cube, Channel::Position) == std::vector{0.0F, 2.0F, 2.5F, 3.0F});
    CHECK(times(document, cube, Channel::Scale) == std::vector{2.5F});
    CHECK(moved.keys[0].time == 2.5F);
    const auto& now = *document.scene().components(document.scene().find(cube)).animation;
    CHECK(now.easing(Channel::Position, 2.5F) == scene::Easing::Hold);
    CHECK(now.sample({}, 2.5F).position.x == 1.0F);
    document.undo();

    // Landing on another key replaces it. Going before 0 stops there.
    CHECK(editor::move_keys(document.scene(), keys, 1.0F).changes[0].animation->position.size() ==
          3);
    CHECK(editor::move_keys(document.scene(), keys, -7.0F).keys[0].time == 0.0F);

    const auto eased = editor::ease_keys(document.scene(), keys, scene::Easing::Linear);
    CHECK(eased.changes[0].animation->easing(Channel::Scale, 1.0F) == scene::Easing::Linear);
    std::vector<KeyRef> every;
    for (const Channel channel : scene::all_channels) {
        for (const float time : times(document, cube, channel)) {
            every.push_back({cube, channel, time});
        }
    }
    document.set_time(3.0F);
    REQUIRE(document.set_animations(editor::remove_keys(document.scene(), every).changes, "Remove")
                .ok());
    CHECK_FALSE(document.scene().components(document.scene().find(cube)).animation.has_value());
    CHECK(local(document, cube).position.x == 3.0F); // It stays where it was seen last.
    document.set_time(0.0F);
    CHECK(local(document, cube).position.x == 3.0F);
    document.undo();
    CHECK(local(document, cube).position.x == 0.0F);

    const std::vector ids{cube};
    CHECK(editor::neighbour_key(document.scene(), ids, 1.0F, true) == 2.0F);
    CHECK(editor::neighbour_key(document.scene(), ids, 1.0F, false) == 0.0F);
    CHECK_FALSE(editor::neighbour_key(document.scene(), ids, 0.0F, false).has_value());
}

TEST_CASE("Ready-made animations end where they begin") {
    const Transform rest{{1, 2, 3}, axis_angle({1, 0, 0}, 0.5F), {1, 2, 1}};
    for (const auto preset : {editor::Preset::Spin, editor::Preset::Float, editor::Preset::Pulse,
                              editor::Preset::Day}) {
        const auto animation = editor::make_preset(preset, rest, 4.0F);
        CHECK(animation.check().ok());
        const Mat4 first = animation.sample(rest, 0.0F).matrix();
        const Mat4 last = animation.sample(rest, 4.0F).matrix();
        const Mat4 middle = animation.sample(rest, 2.0F).matrix();
        float end = 0.0F;
        float change = 0.0F;
        for (std::size_t i = 0; i < 16; ++i) {
            end += std::abs(first.elements.at(i) - last.elements.at(i));
            change += std::abs(first.elements.at(i) - middle.elements.at(i));
        }
        CHECK(end < 1e-4F);
        CHECK(change > 0.2F);
    }
}

TEST_CASE("An animated thing keeps its path when it gets another parent") {
    Document document;
    const EntityId cube = cube_of(document);
    REQUIRE(document.add_keys({cube}, {Channel::Position, Channel::Rotation}).ok());
    document.set_time(4.0F);
    REQUIRE(document.set_transform(cube, {{4, 1, 0}, axis_angle({0, 1, 0}, 1.0F), {1, 1, 1}}).ok());
    document.end_gesture();
    const auto parent = document
                            .create("Parent", std::nullopt, {},
                                    {{3, -2, 1}, axis_angle({0, 0, 1}, 0.7F), {2, 2, 2}})
                            .value();
    const auto world = [&](float time) {
        document.set_time(time);
        return document.scene().world_matrix(document.scene().find(cube));
    };
    const Mat4 ends[] = {world(0.0F), world(2.0F), world(4.0F)};
    document.set_time(1.0F);
    REQUIRE(document.reparent(cube, parent).ok());
    for (int i = 0; i < 3; ++i) {
        const Mat4 now = world(static_cast<float>(i) * 2.0F);
        for (std::size_t e = 0; e < 16; ++e) {
            CHECK(std::abs(now.elements.at(e) - ends[i].elements.at(e)) < 1e-4F);
        }
    }
    document.undo();
    CHECK(document.scene().parent(document.scene().find(cube)) == scene::Entity{});
    CHECK(world(4.0F) == ends[2]);
}

TEST_CASE("Any mixture of changes, playhead moves and undo leads back") {
    std::mt19937 random(11);
    for (int round = 0; round < 30; ++round) {
        Document document;
        const EntityId cube = cube_of(document);
        const EntityId other = document.duplicate(cube).value();
        std::vector<std::string> states{text(document)};
        const auto number = [&](int count) {
            return static_cast<int>(random() % static_cast<unsigned>(count));
        };
        const auto time = [&] { document.set_time(static_cast<float>(number(11)) * 0.5F); };
        for (int step = 0; step < 25; ++step) {
            time();
            const EntityId id = number(2) == 0 ? cube : other;
            const auto amount = static_cast<float>(number(9)) - 4.0F;
            Transform t = local(document, id);
            switch (number(6)) {
            case 0:
                t.position.x = amount;
                CHECK(document.set_transform(id, t).ok());
                break;
            case 1:
                t.rotation = axis_angle({0, 1, 0}, amount);
                CHECK(document.set_transforms({{id, t}}, "Rotate").ok());
                break;
            case 2:
                CHECK(document.add_keys({id}, {all[static_cast<std::size_t>(number(3))]}).ok());
                break;
            case 3: {
                const Channel channel = all[static_cast<std::size_t>(number(3))];
                const auto old = times(document, id, channel);
                if (!old.empty()) {
                    const std::vector<KeyRef> keys{{id, channel, old.front()}};
                    CHECK(document
                              .set_animations(
                                  number(2) == 0
                                      ? editor::remove_keys(document.scene(), keys).changes
                                      : editor::move_keys(document.scene(), keys, amount).changes,
                                  "Keys")
                              .ok());
                }
                break;
            }
            case 4:
                CHECK(document.set_timeline({5.0F + amount * 0.5F, number(2) == 0}).ok());
                break;
            default:
                document.select(id);
                CHECK(document.rename(id, "Name " + std::to_string(step)).ok());
                break;
            }
            document.end_gesture();
            if (text(document) != states.back()) {
                states.push_back(text(document));
            }
        }
        const std::string last = states.back();
        std::size_t state = states.size() - 1;
        while (document.undo_label() != "Duplicate Cube") {
            time();
            document.undo();
            if (text(document) != states[state]) {
                REQUIRE(state > 0);
                --state;
                CHECK(text(document) == states[state]);
            }
        }
        CHECK(state == 0);
        while (document.can_redo()) {
            time();
            document.redo();
        }
        CHECK(text(document) == last);
    }
}
