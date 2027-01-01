// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/document.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <limits>
#include <random>

using namespace nf;
using editor::Document;
using scene::EntityId;
using scene::Transform;

namespace {

std::string text(const Document& document) {
    return scene::scene_to_text(document.scene()).value();
}

EntityId find_by_name(const Document& document, const std::string& name) {
    EntityId id;
    document.scene().visit([&](scene::Entity entity, const Mat4&) {
        if (document.scene().name(entity) == name) {
            id = document.scene().id(entity);
        }
    });
    return id;
}

Transform moved(float x) { return {{x, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}; }

} // namespace

TEST_CASE("Random changes can all be undone and redone exactly") {
    for (unsigned seed = 0; seed < 20; ++seed) {
        std::mt19937 random(seed); // NOLINT: repeatable on purpose
        Document document;
        std::vector<std::string> states{text(document)};
        const auto pick = [&]() -> EntityId {
            std::vector<EntityId> ids{EntityId{}}; // Sometimes none.
            document.scene().visit(
                [&](scene::Entity e, const Mat4&) { ids.push_back(document.scene().id(e)); });
            return ids[random() % ids.size()];
        };
        const auto number = [&] { return static_cast<float>(random() % 2000) / 100.0F - 10.0F; };
        for (int step = 0; step < 200; ++step) {
            // Many of these fail, for example without an entity. That must be harmless.
            switch (random() % 12) {
            case 8:
                document.toggle_selected(pick());
                document.toggle_selected(pick());
                document.toggle_selected(pick());
                (void)document.destroy_selected();
                break;
            case 9:
                document.select(pick());
                document.toggle_selected(pick());
                document.toggle_selected(pick());
                (void)document.duplicate_selected();
                break;
            case 10: {
                document.toggle_selected(pick());
                document.toggle_selected(pick());
                std::vector<std::pair<EntityId, Transform>> changes;
                for (const EntityId id : document.selected_roots()) {
                    changes.emplace_back(id, moved(number()));
                }
                (void)document.set_transforms(changes);
                break;
            }
            case 11:
                (void)document.rename(pick(), "cancelled");
                document.cancel_gesture();
                break;
            case 0:
            case 1:
                (void)document.create("e" + std::to_string(step),
                                      scene::ShapeComponent{scene::Shape::Sphere, {1, 0, 0}},
                                      pick());
                break;
            case 2:
                (void)document.destroy(pick());
                break;
            case 3:
                (void)document.duplicate(pick());
                break;
            case 4:
                (void)document.rename(pick(), "r" + std::to_string(random() % 5));
                break;
            case 5:
                (void)document.set_transform(pick(),
                                             {{number(), number(), number()},
                                              quat_from_euler({number(), number(), number()}),
                                              {number(), 1.0F, number()}});
                break;
            case 6:
                (void)document.set_shape(pick(), std::nullopt);
                break;
            default:
                (void)document.reparent(pick(), pick());
                break;
            }
            document.end_gesture();
            if (text(document) != states.back()) {
                states.push_back(text(document));
            }
        }
        for (std::size_t i = states.size(); i-- > 1;) {
            REQUIRE(text(document) == states[i]);
            document.undo();
        }
        CHECK(text(document) == states[0]);
        CHECK_FALSE(document.can_undo());
        CHECK_FALSE(document.has_unsaved_changes());
        for (std::size_t i = 1; i < states.size(); ++i) {
            document.redo();
            REQUIRE(text(document) == states[i]);
        }
        CHECK_FALSE(document.can_redo());
    }
}

TEST_CASE("One mouse drag is one step") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    const std::string before = text(document);
    for (int i = 1; i <= 10; ++i) {
        REQUIRE(document.set_transform(cube, moved(static_cast<float>(i))).ok());
    }
    document.end_gesture();
    REQUIRE(document.set_transform(cube, moved(99.0F)).ok());
    document.undo();
    CHECK(document.scene().local(document.scene().find(cube)).position.x == 10.0F);
    document.undo();
    CHECK(text(document) == before);
}

TEST_CASE("Different changes in one gesture stay separate steps") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    const EntityId ground = find_by_name(document, "Ground");
    REQUIRE(document.set_transform(cube, moved(1.0F)).ok());
    REQUIRE(document.set_transform(ground, moved(1.0F)).ok());
    REQUIRE(document.rename(ground, "Floor").ok());
    CHECK(document.undo_label() == "Rename Ground");
    document.undo();
    CHECK(document.undo_label() == "Move Ground");
    document.undo();
    CHECK(document.undo_label() == "Move Cube");
}

TEST_CASE("A new change removes what could be redone") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    REQUIRE(document.rename(cube, "A").ok());
    document.undo();
    CHECK(document.redo_label() == "Rename Cube");
    REQUIRE(document.rename(cube, "B").ok());
    CHECK_FALSE(document.can_redo());
    document.undo();
    CHECK(document.scene().name(document.scene().find(cube)) == "Cube");
}

TEST_CASE("Unsaved changes are known exactly") {
    const auto path = std::filesystem::temp_directory_path() / "nexforge_document_test.nfscene";
    Document document;
    CHECK_FALSE(document.has_unsaved_changes());
    const EntityId cube = find_by_name(document, "Cube");
    REQUIRE(document.set_transform(cube, moved(1.0F)).ok());
    CHECK(document.has_unsaved_changes());
    REQUIRE(document.save(path).ok());
    CHECK(document.path() == path);
    CHECK_FALSE(document.has_unsaved_changes());

    // Even without end_gesture(), a change after saving is a new step.
    REQUIRE(document.set_transform(cube, moved(2.0F)).ok());
    CHECK(document.has_unsaved_changes());
    document.undo();
    CHECK_FALSE(document.has_unsaved_changes());
    document.undo();
    CHECK(document.has_unsaved_changes());
    document.redo();
    CHECK_FALSE(document.has_unsaved_changes());

    // A different change that leads to the same number of steps is still a change.
    document.undo();
    REQUIRE(document.set_transform(cube, moved(5.0F)).ok());
    CHECK(document.has_unsaved_changes());

    const auto reopened = Document::open(path);
    REQUIRE(reopened.ok());
    CHECK_FALSE(reopened.value().has_unsaved_changes());
    CHECK_FALSE(reopened.value().can_undo());
    CHECK(reopened.value().scene().size() == 7);

    CHECK_FALSE(document.save(path.parent_path() / "missing" / "x.nfscene").ok());
    CHECK(document.path() == path);
    CHECK(document.has_unsaved_changes());
    std::filesystem::remove(path);
}

TEST_CASE("The selection follows changes and never names something that is gone") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    document.select(cube);
    const EntityId child = document.create("Child", std::nullopt, cube).value();
    CHECK(document.selection() == child);
    REQUIRE(document.destroy(cube).ok());
    CHECK_FALSE(document.selection().valid());
    document.undo();
    CHECK(document.selection() == cube);
    CHECK(document.scene().find(child) != scene::Entity{});
    document.select(EntityId{1, 2});
    CHECK_FALSE(document.selection().valid());
}

TEST_CASE("Changes that change nothing or are not valid are not recorded") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    const EntityId ground = find_by_name(document, "Ground");
    REQUIRE(document.reparent(ground, cube).ok());
    document.undo();
    REQUIRE(document.rename(cube, "Cube").ok());
    REQUIRE(document.reparent(cube, {}).ok());
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(document.set_transform(cube, moved(nan)).ok());
    CHECK_FALSE(document.set_shape(cube, scene::ShapeComponent{{}, {nan, 0, 0}}).ok());
    CHECK_FALSE(document.reparent(cube, cube).ok());
    CHECK_FALSE(document.destroy({1, 2}).ok());
    CHECK_FALSE(document.can_undo());
    CHECK(document.can_redo()); // Still possible, since nothing changed.
}

TEST_CASE("Duplicating copies everything below, next to the original") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    REQUIRE(document.create("Child", std::nullopt, cube).ok());
    const EntityId ground = find_by_name(document, "Ground");
    (void)ground;
    const EntityId copy = document.duplicate(cube).value();
    const auto& scene = document.scene();
    CHECK(document.selection() == copy);
    CHECK(copy != cube);
    CHECK(scene.sibling_index(scene.find(copy)) == scene.sibling_index(scene.find(cube)) + 1);
    REQUIRE(scene.children(scene.find(copy)).size() == 1);
    CHECK(scene.name(scene.children(scene.find(copy))[0]) == "Child");
    CHECK(scene.size() == 10);
}

TEST_CASE("Very long sessions forget the oldest steps") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    for (int i = 0; i < 1500; ++i) {
        REQUIRE(document.set_transform(cube, moved(static_cast<float>(i + 1))).ok());
        document.end_gesture();
    }
    int steps = 0;
    while (document.can_undo()) {
        document.undo();
        ++steps;
    }
    CHECK(steps == 1000);
    CHECK(document.scene().local(document.scene().find(cube)).position.x == 500.0F);
    CHECK(document.has_unsaved_changes()); // The saved state is out of reach.
}

TEST_CASE("Several objects are changed, deleted and copied in one step") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    const EntityId ground = find_by_name(document, "Ground");
    const EntityId child = document.create("Child", std::nullopt, cube).value();
    const std::string before = text(document);

    document.select(cube);
    document.toggle_selected(child);
    document.toggle_selected(ground);
    CHECK(document.selected() == std::vector{cube, child, ground});
    CHECK(document.selection() == ground);
    CHECK(document.selected_roots() == std::vector{cube, ground}); // The child goes along.

    // One drag, in two moves.
    document.end_gesture();
    REQUIRE(document.set_transforms({{cube, moved(1)}, {ground, moved(2)}}).ok());
    REQUIRE(document.set_transforms({{cube, moved(3)}, {ground, moved(4)}}).ok());
    CHECK(document.undo_label() == "Move 2 objects");
    CHECK(document.selected().size() == 3);
    document.undo();
    CHECK(text(document) == before);

    document.select(cube);
    document.toggle_selected(ground);
    REQUIRE(document.duplicate_selected().ok());
    CHECK(document.scene().size() == 11);
    CHECK(document.selected().size() == 2);
    CHECK_FALSE(document.is_selected(cube));
    document.undo();
    CHECK(text(document) == before);

    document.select(ground);
    document.toggle_selected(cube);
    REQUIRE(document.destroy_selected().ok());
    CHECK(document.scene().size() == 5);
    document.undo();
    CHECK(text(document) == before);
    document.toggle_selected(cube);
    CHECK_FALSE(document.is_selected(cube));
}

TEST_CASE("A cancelled drag leaves no trace") {
    Document document;
    const EntityId cube = find_by_name(document, "Cube");
    REQUIRE(document.rename(cube, "Box").ok());
    document.end_gesture();
    const std::string before = text(document);
    REQUIRE(document.set_transforms({{cube, moved(1)}}).ok());
    REQUIRE(document.set_transforms({{cube, moved(2)}}).ok());
    document.cancel_gesture();
    CHECK(text(document) == before);
    CHECK(document.undo_label() == "Rename Cube");
    CHECK_FALSE(document.can_redo());
    document.cancel_gesture(); // Nothing to cancel any more.
    CHECK(text(document) == before);
}

TEST_CASE("A new scene has a sky, and another one can be added in one step") {
    Document document;
    for (const char* name : {"Ground", "Cube", "Sky", "Sun", "Moon", "Clouds", "Fog"}) {
        CAPTURE(name);
        CHECK(find_by_name(document, name).valid());
    }
    CHECK_FALSE(document.can_undo());
    REQUIRE(document.destroy(find_by_name(document, "Sky")).ok());
    CHECK(document.scene().size() == 2);
    const EntityId sky = document.create_sky();
    CHECK(document.selection() == sky);
    CHECK(document.scene().size() == 7);
    CHECK(document.undo_label() == "Create Sky");
    document.undo();
    CHECK(document.scene().size() == 2);
    document.redo();
    CHECK(document.scene().children(document.scene().find(sky)).size() == 4);
}

TEST_CASE("An effect can be taken out of a scene and put into another, as a copy") {
    Document document;
    const EntityId fire = document.create_effect(scene::Effect::Fire, {4, 0, 2});
    REQUIRE(document.rename(fire, "Torch").ok());
    const std::string before = text(document);
    const auto alone = document.extract(fire);
    REQUIRE(alone.ok());
    CHECK(text(document) == before);
    CHECK(scene::check_effect(alone.value()).ok());
    CHECK(alone.value().size() == 5);
    const scene::Entity root = alone.value().children({}).front();
    CHECK(alone.value().local(root).position == Vec3{0, 0, 0});

    // Also from below another entity.
    const EntityId smoke =
        document.scene().id(document.scene().children(document.scene().find(fire)).front());
    const auto part = document.extract(smoke);
    REQUIRE(part.ok());
    CHECK(part.value().size() == 1);

    const std::size_t count = document.scene().size();
    const EntityId copy = document.insert(alone.value(), {1, 2, 3});
    CHECK(copy != fire);
    CHECK(document.selection() == copy);
    CHECK(document.undo_label() == "Create Torch");
    CHECK(document.scene().size() == count + 5);
    CHECK(document.scene().local(document.scene().find(copy)).position == Vec3{1, 2, 3});
    // Twice, so all of them need IDs of their own.
    CHECK(document.insert(alone.value(), {}) != copy);
    document.undo();
    document.undo();
    CHECK(text(document) == before);
    CHECK_FALSE(document.extract({}).ok());
}

TEST_CASE("In a file with an effect, everything stays below its one entity") {
    Document document;
    const EntityId fireworks = document.create_effect(scene::Effect::Fireworks, {2, 0, 0});
    const auto alone = document.extract(fireworks);
    REQUIRE(alone.ok());
    const auto path = std::filesystem::temp_directory_path() / "nexforge_together.nfeffect";
    REQUIRE(scene::save_scene(alone.value(), path).ok());
    auto opened = Document::open(path);
    REQUIRE(opened.ok());
    Document& effect = opened.value();
    const scene::Scene& scene = effect.scene();
    const auto top = [&] { return scene.children({}); };
    const EntityId root = scene.id(top().front());
    effect.keep_together(root);

    const auto lamp = effect.create("Lamp", scene::Components{});
    REQUIRE(lamp.ok());
    CHECK(scene.parent(scene.find(lamp.value())) == top().front());
    REQUIRE(effect.set_transform(root, {{5, 0, 0}, {}, {1, 1, 1}}).ok());
    const EntityId smoke = effect.create_effect(scene::Effect::Smoke, {1, 2, 3});
    CHECK(scene.world_matrix(scene.find(smoke)).at(0, 3) == doctest::Approx(1.0F));
    const EntityId inner = scene.id(scene.children(scene.find(smoke)).front());
    REQUIRE(effect.reparent(inner, {}).ok()); // To the top level.
    CHECK(scene.parent(scene.find(inner)) == top().front());
    CHECK(top().size() == 1);

    CHECK_FALSE(effect.destroy(root).ok());
    CHECK_FALSE(effect.duplicate(root).ok());
    effect.select(root);
    CHECK_FALSE(effect.destroy_selected().ok());
    CHECK_FALSE(effect.duplicate_selected().ok());
    CHECK(top().size() == 1);
    while (effect.can_undo()) {
        effect.undo();
    }
    CHECK(top().size() == 1);
    std::filesystem::remove(path);
}

TEST_CASE("An emitter that is renamed is still found by those that follow it") {
    Document document;
    const EntityId fireworks = document.create_effect(scene::Effect::Fireworks, {});
    const scene::Scene& scene = document.scene();
    const auto parts = scene::emitters_in(scene, scene.find(fireworks));
    REQUIRE(parts.size() == 2);
    const auto source = [&] {
        return scene.components(parts[1])
            .particles->find(scene::ModuleType::SpawnFromOther)
            ->source;
    };
    CHECK(source() == "Rockets");
    REQUIRE(document.rename(scene.id(parts[0]), "Shells").ok());
    CHECK(source() == "Shells");
    CHECK(document.undo_label() == "Rename Rockets");
    document.undo();
    CHECK(source() == "Rockets");
    CHECK(scene.name(parts[0]) == "Rockets");
}
