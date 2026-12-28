// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/scene.hpp"

#include <doctest/doctest.h>

#include <limits>
#include <string>
#include <unordered_set>

using namespace nf;
using namespace nf::scene;

namespace {

Transform at(Vec3 position) { return {position, {}, {1.0F, 1.0F, 1.0F}}; }

Vec3 world_position(const Scene& scene, Entity entity) {
    return transform_point(scene.world_matrix(entity), {});
}

/// The largest distance between where two matrices put some test points.
float difference(const Mat4& a, const Mat4& b) {
    float largest = 0.0F;
    for (const Vec3 p : {Vec3{}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
        largest = std::max(largest, length(transform_point(a, p) - transform_point(b, p)));
    }
    return largest;
}

std::string outline(const Scene& scene) {
    std::string text;
    scene.visit([&](Entity entity, const Mat4&) { text += scene.name(entity) + " "; });
    return text;
}

} // namespace

TEST_CASE("Entity IDs never repeat and survive being written as text") {
    std::unordered_set<EntityId, EntityIdHash> ids;
    for (int i = 0; i < 1'000'000; ++i) {
        ids.insert(EntityId::generate());
    }
    CHECK(ids.size() == 1'000'000);
    const EntityId id = *ids.begin();
    CHECK(EntityId::parse(id.to_string()) == id);
    CHECK(EntityId{0x1, 0xAB}.to_string() == "000000000000000100000000000000ab");
}

TEST_CASE("Text that is not an ID is refused") {
    for (const char* text :
         {"", "12", "00000000000000000000000000000000", "0000000000000001000000000000000g",
          "-0000000000000010000000000000001", "0x000000000000010000000000000001",
          "000000000000000100000000000000011"}) {
        CAPTURE(text);
        CHECK_FALSE(EntityId::parse(text).has_value());
    }
}

TEST_CASE("Entities can be found by ID, until they are destroyed") {
    Scene scene;
    const Entity entity = scene.create("Lamp");
    const EntityId id = scene.id(entity);
    CHECK(scene.find(id) == entity);
    CHECK_FALSE(scene.create_with_id(id, "Copy").ok());
    CHECK_FALSE(scene.create_with_id({}, "No ID").ok());
    scene.destroy(entity);
    CHECK_FALSE(scene.exists(entity));
    CHECK(scene.find(id) == Entity{});
    // The ID is free again, which undo depends on.
    CHECK(scene.create_with_id(id, "Lamp").ok());
}

TEST_CASE("Destroying an entity destroys everything below it and nothing else") {
    Scene scene;
    const Entity root = scene.create("root");
    const Entity a = scene.create("a", root);
    const Entity a1 = scene.create("a1", a);
    const Entity b = scene.create("b", root);
    scene.destroy(a);
    CHECK_FALSE(scene.exists(a1));
    CHECK(scene.exists(b));
    CHECK(scene.size() == 2);
    CHECK(outline(scene) == "root b ");
}

TEST_CASE("Children move, turn and grow with their parent") {
    Scene scene;
    const Entity parent = scene.create("parent");
    const Entity child = scene.create("child", parent);
    REQUIRE(scene
                .set_local(parent, {{10.0F, 0.0F, 0.0F},
                                    axis_angle({0.0F, 1.0F, 0.0F}, radians(90.0F)),
                                    {2.0F, 2.0F, 2.0F}})
                .ok());
    REQUIRE(scene.set_local(child, at({0.0F, 0.0F, 1.0F})).ok());
    // Z turns into X, and doubles.
    CHECK(length(world_position(scene, child) - Vec3{12.0F, 0.0F, 0.0F}) < 1e-5F);
    scene.visit([&](Entity entity, const Mat4& world) {
        CHECK(difference(world, scene.world_matrix(entity)) < 1e-5F);
    });
}

TEST_CASE("An entity cannot become its own ancestor") {
    Scene scene;
    const Entity a = scene.create("a");
    const Entity b = scene.create("b", a);
    const Entity c = scene.create("c", b);
    for (const Entity target : {a, b, c}) {
        CHECK_FALSE(scene.set_parent(a, target, ReparentMode::KeepLocal).ok());
    }
    CHECK(outline(scene) == "a b c ");
    CHECK(scene.parent(a) == Entity{});
    CHECK(scene.is_ancestor(a, c));
    CHECK_FALSE(scene.is_ancestor(c, a));
    CHECK_FALSE(scene.is_ancestor(a, a));
}

TEST_CASE("Changing the parent keeps the local or the world transform") {
    Scene scene;
    const Entity old_parent = scene.create("old");
    const Entity new_parent = scene.create("new");
    const Entity child = scene.create("child", old_parent);
    REQUIRE(scene.set_local(old_parent, at({5.0F, 0.0F, 0.0F})).ok());
    REQUIRE(scene
                .set_local(
                    new_parent,
                    {{1.0F, 2.0F, 3.0F}, axis_angle({1.0F, 1.0F, 0.0F}, 2.0F), {0.5F, 0.5F, 0.5F}})
                .ok());
    // The child is mirrored and unevenly scaled, which must survive as well.
    const Transform local{{1.0F, 1.0F, 1.0F}, axis_angle({0.0F, 0.3F, 1.0F}, 0.7F), {1, -2, 3}};
    REQUIRE(scene.set_local(child, local).ok());

    const Mat4 before = scene.world_matrix(child);
    REQUIRE(scene.set_parent(child, new_parent, ReparentMode::KeepWorld).ok());
    CHECK(scene.parent(child) == new_parent);
    CHECK(scene.children(old_parent).empty());
    CHECK(difference(scene.world_matrix(child), before) < 1e-4F);

    REQUIRE(scene.set_parent(child, {}, ReparentMode::KeepWorld).ok());
    CHECK(difference(scene.world_matrix(child), before) < 1e-4F);
    CHECK(outline(scene) == "old new child ");

    const Transform kept = scene.local(child);
    REQUIRE(scene.set_parent(child, old_parent, ReparentMode::KeepLocal).ok());
    CHECK(scene.local(child) == kept);
}

TEST_CASE("Keeping the world place under a flattened parent fails and changes nothing") {
    Scene scene;
    const Entity flat = scene.create("flat");
    const Entity child = scene.create("child");
    REQUIRE(scene.set_local(flat, {{}, {}, {1.0F, 0.0F, 1.0F}}).ok());
    CHECK_FALSE(scene.set_parent(child, flat, ReparentMode::KeepWorld).ok());
    CHECK(scene.parent(child) == Entity{});
    CHECK(outline(scene) == "flat child ");
    CHECK(scene.set_parent(child, flat, ReparentMode::KeepLocal).ok());
}

TEST_CASE("Entities can change places with their siblings") {
    Scene scene;
    const Entity a = scene.create("a");
    (void)scene.create("b");
    const Entity c = scene.create("c");
    CHECK(scene.sibling_index(c) == 2);
    scene.set_sibling_index(c, 0);
    CHECK(outline(scene) == "c a b ");
    scene.set_sibling_index(a, 99);
    CHECK(outline(scene) == "c b a ");
    CHECK(scene.sibling_index(a) == 2);
}

TEST_CASE("Invalid transforms are refused") {
    Scene scene;
    const Entity entity = scene.create("entity");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(scene.set_local(entity, at({nan, 0.0F, 0.0F})).ok());
    CHECK_FALSE(scene.set_local(entity, {{}, {0.0F, 0.0F, 0.0F, 0.0F}, {1, 1, 1}}).ok());
    CHECK_FALSE(scene.set_local(entity, {{}, {0.0F, nan, 0.0F, 1.0F}, {1, 1, 1}}).ok());
    CHECK(scene.local(entity) == Transform{});
    CHECK_FALSE(scene.set_shape(entity, ShapeComponent{Shape::Cube, {0.0F, nan, 0.0F}}).ok());
    CHECK_FALSE(scene.shape(entity).has_value());
}

TEST_CASE("Very deep hierarchies work") {
    Scene scene;
    const Entity root = scene.create("0");
    Entity last = root;
    for (int i = 0; i < 100'000; ++i) {
        last = scene.create("n", last);
    }
    std::size_t visited = 0;
    scene.visit([&](Entity, const Mat4&) { ++visited; });
    CHECK(visited == 100'001);
    scene.destroy(root);
    CHECK(scene.size() == 0);
}
