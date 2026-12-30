// SPDX-License-Identifier: Apache-2.0
//
// Physics, compared with formulas, and playing scenes.
#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/geometry/primitives.hpp"
#include "nexforge/physics/world.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene_physics/scene_player.hpp"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace nf;
using physics::BodyDesc;
using physics::Collider;
using physics::World;
using scene::BodyComponent;
using scene::Entity;
using scene::Shape;

namespace {

constexpr float dt = ScenePlayer::step_seconds;

Collider box(Vec3 half_size) {
    Collider collider;
    collider.half_size = half_size;
    return collider;
}

Collider ball(float radius) {
    Collider collider;
    collider.type = Collider::Type::Sphere;
    collider.radius = radius;
    return collider;
}

BodyDesc body(bool moving, Vec3 position, Collider collider) {
    BodyDesc desc;
    desc.moving = moving;
    desc.pose.position = position;
    desc.colliders.push_back(std::move(collider));
    return desc;
}

/// Its surface is at a height of 0.
BodyDesc floor_body() { return body(false, {0.0F, -1.0F, 0.0F}, box({50.0F, 1.0F, 50.0F})); }

/// A scene with a floor, and helpers to add things.
struct Stage {
    scene::Scene scene;
    Entity floor = add(Shape::Plane, {}, BodyComponent::Type::Fixed, {10.0F, 1.0F, 10.0F});

    Entity add(Shape shape, Vec3 position, std::optional<BodyComponent::Type> type,
               Vec3 scale = {1.0F, 1.0F, 1.0F}, Entity parent = {}) {
        const Entity entity = scene.create("Thing", parent);
        scene::Components components;
        components.shape = scene::ShapeComponent{shape};
        if (type) {
            components.body = BodyComponent{*type};
        }
        REQUIRE(scene.set_components(entity, components).ok());
        REQUIRE(scene.set_local(entity, {position, {}, scale}).ok());
        return entity;
    }
    std::unique_ptr<ScenePlayer> play() const {
        return ScenePlayer::create(scene, nullptr).value();
    }
};

Vec3 place(const ScenePlayer& player, Entity entity) {
    return transform_point(player.scene().world_matrix(entity), {});
}

} // namespace

TEST_CASE("A falling body follows the formula, whatever its mass") {
    const auto world = World::create().value();
    BodyDesc light = body(true, {0.0F, 100.0F, 0.0F}, ball(0.5F));
    light.mass = 0.1F;
    BodyDesc heavy = body(true, {5.0F, 100.0F, 0.0F}, box({0.5F, 0.5F, 0.5F}));
    heavy.mass = 1000.0F;
    const auto a = world->add(light).value();
    const auto b = world->add(heavy).value();
    world->set_velocity(b, {3.0F, 0.0F, 0.0F});
    for (int i = 0; i < 120; ++i) {
        world->step(dt);
    }
    // g t^2 / 2 is 19.62 m after two seconds. Steps of 1/60 s add g t dt / 2.
    const float fallen = 100.0F - (0.5F * physics::gravity * 4.0F + physics::gravity * dt);
    CHECK(world->pose(a).position.y == doctest::Approx(fallen).epsilon(0.0005));
    CHECK(world->pose(b).position.y == doctest::Approx(fallen).epsilon(0.0005));
    CHECK(world->pose(b).position.x == doctest::Approx(11.0F).epsilon(0.0005));
    CHECK(world->velocity(a).y == doctest::Approx(-2.0F * physics::gravity).epsilon(0.0005));
}

TEST_CASE("A stack of boxes stands, comes to rest and hardly sinks in") {
    const auto world = World::create().value();
    REQUIRE(world->add(floor_body()).ok());
    std::vector<physics::BodyHandle> stack;
    for (int i = 0; i < 5; ++i) {
        const float height = 0.5F + static_cast<float>(i);
        stack.push_back(
            world->add(body(true, {0.0F, height, 0.0F}, box({0.5F, 0.5F, 0.5F}))).value());
    }
    for (int i = 0; i < 300; ++i) {
        world->step(dt);
    }
    for (std::size_t i = 0; i < stack.size(); ++i) {
        const auto pose = world->pose(stack[i]);
        CHECK(std::abs(pose.position.y - (0.5F + static_cast<float>(i))) < 0.02F);
        CHECK(std::abs(pose.position.x) < 0.01F);
        CHECK(std::abs(pose.rotation.w) > 0.9999F);
        CHECK(world->sleeping(stack[i]));
    }
}

TEST_CASE("Bounce and friction do what their numbers say") {
    const auto world = World::create().value();
    REQUIRE(world->add(floor_body()).ok());
    BodyDesc rubber = body(true, {0.0F, 2.5F, 0.0F}, ball(0.5F));
    rubber.bounce = 0.8F;
    BodyDesc lead = body(true, {3.0F, 2.5F, 0.0F}, ball(0.5F));
    BodyDesc ice = body(true, {0.0F, 0.5F, 10.0F}, box({0.5F, 0.5F, 0.5F}));
    ice.friction = 0.0F;
    BodyDesc rough = body(true, {0.0F, 0.5F, 20.0F}, box({0.5F, 0.5F, 0.5F}));
    const auto high = world->add(rubber).value();
    const auto low = world->add(lead).value();
    const auto slides = world->add(ice).value();
    const auto stops = world->add(rough).value();
    world->set_velocity(slides, {4.0F, 0.0F, 0.0F});
    world->set_velocity(stops, {4.0F, 0.0F, 0.0F});
    float high_top = 0.0F;
    float low_top = 0.0F;
    for (int i = 0; i < 120; ++i) {
        world->step(dt);
        if (i > 45) { // After the first contact, at 0.64 s.
            high_top = std::max(high_top, world->pose(high).position.y - 0.5F);
            low_top = std::max(low_top, world->pose(low).position.y - 0.5F);
        }
    }
    // A bounce of 0.8 keeps 0.64 of the height of 2 m.
    CHECK(high_top == doctest::Approx(1.28F).epsilon(0.06));
    CHECK(low_top < 0.02F);
    CHECK(world->pose(slides).position.x == doctest::Approx(8.0F).epsilon(0.02));
    // v^2 / (2 mu g), and both surfaces have a friction of 0.5.
    CHECK(world->pose(stops).position.x == doctest::Approx(1.63F).epsilon(0.05));
}

TEST_CASE("A fast ball does not pass through a thin wall") {
    const auto world = World::create().value();
    REQUIRE(world->add(body(false, {0.0F, 0.0F, 0.0F}, box({0.01F, 5.0F, 5.0F}))).ok());
    const auto bullet = world->add(body(true, {-10.0F, 0.0F, 0.0F}, ball(0.05F))).value();
    world->set_velocity(bullet, {200.0F, 0.0F, 0.0F});
    for (int i = 0; i < 30; ++i) {
        world->step(dt);
    }
    CHECK(world->pose(bullet).position.x < 0.0F);
}

TEST_CASE("Every computer gets the same result, to the last bit") {
    const auto world = World::create().value();
    REQUIRE(world->add(floor_body()).ok());
    std::vector<physics::BodyHandle> pile;
    for (int i = 0; i < 60; ++i) {
        // Only fractions that every computer stores exactly.
        const Vec3 position{static_cast<float>(i % 3) * 0.375F, 1.0F + static_cast<float>(i),
                            static_cast<float>(i % 5) * 0.125F};
        BodyDesc desc = body(true, position, i % 2 == 0 ? box({0.5F, 0.25F, 0.375F}) : ball(0.5F));
        desc.bounce = 0.25F;
        pile.push_back(world->add(desc).value());
    }
    for (int i = 0; i < 600; ++i) {
        world->step(dt);
    }
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (const auto thing : pile) {
        const auto pose = world->pose(thing);
        for (const float number : {pose.position.x, pose.position.y, pose.position.z,
                                   pose.rotation.x, pose.rotation.y, pose.rotation.z}) {
            hash = (hash ^ std::bit_cast<std::uint32_t>(number)) * 0x100000001B3ULL;
        }
    }
    // Changes only with another version of Jolt or other settings in jolt_world.cpp.
    CHECK(hash == 5303640610962084544ULL);
}

TEST_CASE("Bodies that make no sense are refused") {
    const auto world = World::create().value();
    CHECK_FALSE(world->add({}).ok());
    BodyDesc desc = body(true, {}, ball(1.0F));
    desc.mass = 0.0F;
    CHECK_FALSE(world->add(desc).ok());
    desc = body(true, {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}, ball(1.0F));
    CHECK_FALSE(world->add(desc).ok());
    Collider mesh;
    mesh.type = Collider::Type::Mesh;
    mesh.points = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    mesh.indices = {0, 1, 7};
    CHECK_FALSE(world->add(body(false, {}, mesh)).ok());
    mesh.indices = {0, 0, 0};
    CHECK_FALSE(world->add(body(false, {}, mesh)).ok());
    // A hull without volume still becomes something solid.
    Collider flat;
    flat.type = Collider::Type::Hull;
    for (const std::size_t count : {1U, 2U, 3U}) {
        flat.points.assign(mesh.points.begin(),
                           mesh.points.begin() + static_cast<std::ptrdiff_t>(count));
        CHECK(world->add(body(true, {0.0F, 5.0F, 0.0F}, flat)).ok());
    }
    world->step(dt);
}

TEST_CASE("Playing drops a cube onto a plane and leaves the original scene alone") {
    Stage stage;
    const Entity cube = stage.add(Shape::Cube, {0.0F, 3.0F, 0.0F}, BodyComponent::Type::Moving);
    const Entity ghost = stage.add(Shape::Sphere, {2.0F, 3.0F, 0.0F}, std::nullopt);
    const std::string before = scene::scene_to_text(stage.scene).value();
    const auto player = stage.play();
    CHECK(player->warnings().empty());
    CHECK(player->moving_count() == 1);
    CHECK(scene::scene_to_text(player->scene()).value() == before);
    for (int i = 0; i < 180; ++i) {
        player->step();
    }
    CHECK(player->time() == doctest::Approx(3.0));
    CHECK(place(*player, cube).y == doctest::Approx(0.5F).epsilon(0.01));
    CHECK(place(*player, ghost) == Vec3{2.0F, 3.0F, 0.0F}); // Not solid, so it stays.
    CHECK(scene::scene_to_text(stage.scene).value() == before);
}

TEST_CASE("Scenes play the same at every frame rate, and smoothly") {
    Stage stage;
    // Things that hit each other off centre, where any difference would grow quickly.
    std::vector<Entity> things;
    for (int i = 0; i < 12; ++i) {
        const auto n = static_cast<float>(i);
        things.push_back(stage.add(i % 3 == 0 ? Shape::Sphere : Shape::Cube,
                                   {0.13F * std::sin(n * 2.0F), 1.0F + n * 1.1F, 0.1F * n * 0.3F},
                                   BodyComponent::Type::Moving));
    }
    const auto run = [&](float frames_per_second) {
        auto player = stage.play();
        // Until just after the same step, in whatever number of frames.
        while (player->time() < 2.999) {
            player->advance(1.0F / frames_per_second);
        }
        while (player->time() < 3.2) {
            player->step(); // Shows the exact places.
        }
        CHECK(player->time() < 3.25);
        return player;
    };
    const auto slow = run(30.0F);
    const auto fast = run(144.0F);
    REQUIRE(slow->time() == doctest::Approx(fast->time()));
    bool moved = false;
    for (const Entity thing : things) {
        CHECK(place(*slow, thing) == place(*fast, thing));
        moved |= std::abs(place(*slow, thing).x) > 0.5F;
    }
    CHECK(moved); // The tower fell over, so the comparison means something.

    // At 144 pictures per second, each one shows a new place.
    Stage falling;
    const Entity stone =
        falling.add(Shape::Sphere, {0.0F, 50.0F, 0.0F}, BodyComponent::Type::Moving);
    const auto player = falling.play();
    for (int i = 0; i < 40; ++i) {
        player->advance(1.0F / 144.0F);
    }
    for (int i = 0; i < 40; ++i) {
        const float last = place(*player, stone).y;
        const float speed = physics::gravity * static_cast<float>(41 + i) / 144.0F;
        player->advance(1.0F / 144.0F);
        const float expected = speed / 144.0F; // About 2 cm, too little for doctest::Approx.
        CHECK(std::abs(last - place(*player, stone).y - expected) < 0.1F * expected);
    }
    // A long pause does not make things jump.
    const float last = place(*player, stone).y;
    player->advance(60.0F);
    CHECK(last - place(*player, stone).y < 1.5F);
}

TEST_CASE("Children move with their parents, and fixed ones are a solid part of them") {
    Stage stage;
    // A table: a top without support in the middle, and four fixed legs.
    const Entity top =
        stage.add(Shape::Cube, {0.0F, 2.0F, 0.0F}, BodyComponent::Type::Moving, {2.0F, 0.1F, 2.0F});
    Entity leg;
    for (const float x : {-0.45F, 0.45F}) {
        for (const float z : {-0.45F, 0.45F}) {
            // 1 m long: the parent's scale counts.
            leg = stage.add(Shape::Cube, {x, -5.5F, z}, BodyComponent::Type::Fixed,
                            {0.05F, 10.0F, 0.05F}, top);
        }
    }
    // A ball in a group that is turned and moved.
    const Entity group = stage.scene.create("Group");
    REQUIRE(stage.scene
                .set_local(group, {{2.0F, 1.0F, 0.0F},
                                   quat_from_euler({0.0F, radians(90.0F), 0.0F}),
                                   {2.0F, 2.0F, 2.0F}})
                .ok());
    const Entity ball_in_group = stage.add(Shape::Sphere, {0.0F, 2.0F, 1.0F},
                                           BodyComponent::Type::Moving, {1.0F, 1.0F, 1.0F}, group);
    CHECK(length(transform_point(stage.scene.world_matrix(ball_in_group), {}) -
                 Vec3{4.0F, 5.0F, 0.0F}) < 1e-4F);

    const auto player = stage.play();
    CHECK(player->moving_count() == 2);
    for (int i = 0; i < 240; ++i) {
        player->step();
    }
    CHECK(place(*player, top).y == doctest::Approx(1.05F).epsilon(0.01));
    CHECK(place(*player, leg).y == doctest::Approx(0.5F).epsilon(0.02));
    CHECK(place(*player, ball_in_group).y == doctest::Approx(1.0F).epsilon(0.01));
    CHECK(place(*player, group) == Vec3{2.0F, 1.0F, 0.0F});
}

TEST_CASE("Scaled, turned and mirrored things are solid where they are seen") {
    Stage stage;
    const auto turned = [&](Entity entity, Vec3 degrees) {
        scene::Transform t = stage.scene.local(entity);
        t.rotation = quat_from_euler(degrees * radians(1.0F));
        REQUIRE(stage.scene.set_local(entity, t).ok());
    };
    const Entity egg = stage.add(Shape::Sphere, {-4.0F, 2.0F, 0.0F}, BodyComponent::Type::Moving,
                                 {2.0F, 0.6F, 2.0F});
    const Entity mirrored = stage.add(Shape::Cube, {0.0F, 2.0F, 0.0F}, BodyComponent::Type::Moving,
                                      {-1.0F, 1.0F, 1.0F});
    const Entity standing =
        stage.add(Shape::Cube, {4.0F, 2.5F, 0.0F}, BodyComponent::Type::Moving, {1.0F, 1.0F, 3.0F});
    turned(standing, {90.0F, 0.0F, 0.0F});
    const auto player = stage.play();
    CHECK(player->warnings().empty());
    for (int i = 0; i < 240; ++i) {
        player->step();
    }
    CHECK(place(*player, egg).y == doctest::Approx(0.3F).epsilon(0.05));
    CHECK(place(*player, mirrored).y == doctest::Approx(0.5F).epsilon(0.02));
    CHECK(place(*player, standing).y == doctest::Approx(1.5F).epsilon(0.02));
    CHECK(determinant3(player->scene().world_matrix(mirrored)) == doctest::Approx(-1.0));
}

TEST_CASE("Models are solid: exactly when fixed, as a hull when moving") {
    // A ring-like model: two blocks with a gap between them.
    model::Model gate;
    gate.meshes.push_back(geometry::make_cube());
    gate.materials.emplace_back();
    gate.parts.push_back({0, 0, translation({-1.5F, 0.5F, 0.0F})});
    gate.parts.push_back({0, 0, translation({1.5F, 0.5F, 0.0F})});
    const AssetId id{1, 1};

    Stage stage;
    const auto add_gate = [&](Vec3 position, BodyComponent::Type type) {
        const Entity entity = stage.scene.create("Gate");
        scene::Components components;
        components.model = scene::ModelComponent{id};
        components.body = BodyComponent{type};
        REQUIRE(stage.scene.set_components(entity, components).ok());
        REQUIRE(stage.scene.set_local(entity, {position, {}, {1.0F, 1.0F, 1.0F}}).ok());
        return entity;
    };
    (void)add_gate({}, BodyComponent::Type::Fixed);
    const Entity falling_gate = add_gate({0.0F, 3.0F, 5.0F - 1.0F}, BodyComponent::Type::Moving);
    const Entity through =
        stage.add(Shape::Sphere, {0.0F, 3.0F, 0.0F}, BodyComponent::Type::Moving);
    const Entity on_top = stage.add(Shape::Cube, {1.5F, 3.0F, 0.0F}, BodyComponent::Type::Moving);
    const auto player = ScenePlayer::create(stage.scene, [&](AssetId wanted) {
                            return wanted == id ? &gate : nullptr;
                        }).value();
    CHECK(player->warnings().empty());
    for (int i = 0; i < 180; ++i) {
        player->step();
    }
    CHECK(place(*player, through).y == doctest::Approx(0.5F).epsilon(0.02));
    CHECK(place(*player, on_top).y == doctest::Approx(1.5F).epsilon(0.02));
    CHECK(std::abs(place(*player, falling_gate).y) < 0.02F);

    // Without the model there is nothing to be solid with. That is said, and does no harm.
    const auto missing = stage.play();
    CHECK(missing->warnings().size() == 2);
    missing->step();
}

TEST_CASE("Strange scenes can be played") {
    scene::Scene scene;
    const auto add = [&](const scene::Transform& local, Entity parent = {}) {
        const Entity entity = scene.create("Strange", parent);
        scene::Components components;
        components.shape = scene::ShapeComponent{};
        components.body = BodyComponent{BodyComponent::Type::Moving};
        REQUIRE(scene.set_components(entity, components).ok());
        REQUIRE(scene.set_local(entity, local).ok());
        return entity;
    };
    add({{}, {}, {0.0F, 0.0F, 0.0F}});
    const Entity flat = add({{1.0F, 0.0F, 0.0F}, {}, {1.0F, 0.0F, 1.0F}});
    add({}, flat);
    add({{1.0e30F, 0.0F, 0.0F}, {}, {1.0e20F, 1.0F, 1.0F}});
    add({{0.0F, 5.0F, 0.0F}, {}, {1.0e-20F, 1.0F, 1.0F}});
    add({{0.0F, 9.0F, 0.0F}, {}, {15000.0F, 0.001F, 1.0F}});
    add({{0.0F, 1.0e6F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}});
    const auto player = ScenePlayer::create(scene, nullptr);
    REQUIRE(player.ok());
    for (int i = 0; i < 60; ++i) {
        player.value()->step();
    }
    CHECK_FALSE(player.value()->warnings().empty());
    player.value()->scene().visit(
        [&](Entity entity, const Mat4&) { CHECK(player.value()->scene().local(entity).valid()); });
}

TEST_CASE("Modeled shapes are solid in their own form") {
    // A bowl that stands still, which is a cube with a pit in its top, and a ball above it.
    geometry::PolyMesh cube = geometry::poly_cube();
    auto pit = geometry::inset_faces(cube, {4}, 0.1F);
    REQUIRE(pit.ok());
    pit = geometry::extrude_faces(pit.value().mesh, pit.value().faces);
    REQUIRE(pit.ok());
    for (const auto p : pit.value().points) {
        pit.value().mesh.points[p].y -= 0.8F;
    }
    scene::Scene scene;
    const auto bowl = scene.create("Bowl");
    scene::Components parts;
    parts.shape.emplace().shape = scene::Shape::Custom;
    parts.shape->mesh = scene::MeshRef(pit.value().mesh);
    parts.body = scene::BodyComponent{};
    REQUIRE(scene.set_components(bowl, parts).ok());
    const auto ball = scene.create("Ball");
    scene::Components round;
    round.shape = scene::ShapeComponent{scene::Shape::Sphere};
    round.body = scene::BodyComponent{scene::BodyComponent::Type::Moving};
    REQUIRE(scene.set_components(ball, round).ok());
    REQUIRE(scene.set_local(ball, {{0.05F, 1.0F, 0}, {}, {0.4F, 0.4F, 0.4F}}).ok());
    // And a modeled one that falls beside it onto a floor.
    const auto floor = scene.create("Floor");
    scene::Components flat;
    flat.shape = scene::ShapeComponent{scene::Shape::Plane};
    flat.body = scene::BodyComponent{};
    REQUIRE(scene.set_components(floor, flat).ok());
    REQUIRE(scene.set_local(floor, {{0, -0.5F, 0}, {}, {20, 1, 20}}).ok());
    const auto cone = scene.create("Cone");
    parts.shape->mesh = scene::MeshRef(geometry::poly_cone());
    parts.body->type = scene::BodyComponent::Type::Moving;
    REQUIRE(scene.set_components(cone, parts).ok());
    REQUIRE(scene.set_local(cone, {{3, 0.5F, 0}, {}, {1, 1, 1}}).ok());

    const auto player = ScenePlayer::create(scene, {});
    REQUIRE(player.ok());
    CHECK(player.value()->warnings().empty());
    for (int i = 0; i < 240; ++i) {
        player.value()->step();
    }
    const scene::Scene& after = player.value()->scene();
    // The ball lies on the ground of the pit, not on a lid.
    CHECK(after.local(ball).position.y == doctest::Approx(-0.1F).epsilon(0.3));
    CHECK(after.local(ball).position.y < 0.0F);
    CHECK(after.local(cone).position.y == doctest::Approx(0.0F).epsilon(0.05));
}
