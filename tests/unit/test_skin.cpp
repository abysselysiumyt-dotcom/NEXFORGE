// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/geometry/skin.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "nexforge/scene/skin.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <ostream>

using namespace nf;
using namespace nf::geometry;
using namespace nf::scene;

namespace {

bool near(Vec3 a, Vec3 b, float within = 1e-4F) { return length(a - b) < within; }

/// A bar along Y from 0 to 2, with a ring of points every 0.1.
PolyMesh bar() {
    PolyMesh mesh;
    constexpr int rings = 21;
    for (int ring = 0; ring < rings; ++ring) {
        const float y = static_cast<float>(ring) * 0.1F;
        for (const auto& [x, z] : {std::pair{-0.1F, 0.1F}, std::pair{0.1F, 0.1F},
                                   std::pair{0.1F, -0.1F}, std::pair{-0.1F, -0.1F}}) {
            mesh.points.push_back({x, y, z});
        }
    }
    for (std::uint32_t ring = 0; ring + 1 < rings; ++ring) {
        for (std::uint32_t side = 0; side < 4; ++side) {
            const std::uint32_t a = ring * 4 + side;
            const std::uint32_t b = ring * 4 + (side + 1) % 4;
            mesh.faces.push_back({a, b, b + 4, a + 4});
        }
    }
    mesh.faces.push_back({3, 2, 1, 0});
    mesh.faces.push_back({80, 81, 82, 83});
    return mesh;
}
const std::array<BoneLine, 2> two_bones{
    {{{}, {0.0F, 1.0F, 0.0F}}, {{0.0F, 1.0F, 0.0F}, {0.0F, 2.0F, 0.0F}}}};

/// The bar with a chain of two bones and automatic weights.
struct Rigged {
    Scene scene;
    Entity object = scene.create("Bar");
    std::vector<Entity> bones;

    explicit Rigged(Vec3 scale = {1.0F, 1.0F, 1.0F}) {
        const PolyMesh mesh = bar();
        Transform place;
        place.position = {3.0F, 1.0F, -2.0F};
        place.rotation = axis_angle({0.0F, 1.0F, 0.0F}, 0.7F);
        place.scale = scale;
        REQUIRE(scene.set_local(object, place));
        const Scene made = make_skeleton(Skeleton::Chain, surface_of(mesh), scale, 2);
        const Entity root = made.children({}).front();
        const Entity own = scene.create("Skeleton", object);
        REQUIRE(scene.set_local(own, made.local(root)));
        Entity parent = own;
        for (const Entity bone : bones_below(made, root)) {
            parent = scene.create(made.name(bone), parent);
            REQUIRE(scene.set_local(parent, made.local(bone)));
            REQUIRE(scene.set_components(parent, made.components(bone)));
        }
        bones = bones_below(scene, object);
        Components components;
        components.shape.emplace();
        components.shape->shape = Shape::Custom;
        components.shape->mesh = MeshRef(mesh);
        SkinComponent& skin = components.skin.emplace();
        std::vector<BoneLine> lines;
        for (const Entity bone : bones) {
            skin.bones.push_back({scene.id(bone), matrix_between(scene, bone, object)});
            lines.push_back(bone_line(scene, object, bone));
        }
        skin.weights = WeightsRef(automatic_weights(surface_of(mesh), lines));
        REQUIRE(scene.set_components(object, components));
    }
};

} // namespace

TEST_CASE("The weights of a point always add up") {
    PointWeights point;
    point.set(3, 0.6F);
    CHECK(point.of(3) == doctest::Approx(0.6F));
    CHECK(point.sum() == doctest::Approx(0.6F)); // The object itself has the rest.
    point.set(5, 1.0F);
    CHECK(point.of(3) == 0.0F);
    CHECK(point.of(5) == 1.0F);
    point.set(3, 0.25F);
    CHECK(point.of(5) == doctest::Approx(0.75F));
    point.set(3, 0.05F); // What it gives up goes back.
    CHECK(point.of(5) == doctest::Approx(0.95F));
    CHECK(point.bones[0] == 5);

    PointWeights full;
    for (std::uint32_t bone = 0; bone < 6; ++bone) {
        full.set(bone, 0.3F);
        CHECK(full.sum() <= 1.0001F);
        CHECK(full.of(bone) == doctest::Approx(0.3F).epsilon(0.01));
    }
    full.set(5, 0.0F);
    CHECK(full.of(5) == 0.0F);
    CHECK(full.sum() > 0.99F);
}

TEST_CASE("Automatic weights follow the nearest bone and blend at the joint") {
    const PolyMesh mesh = bar();
    const auto weights = automatic_weights(surface_of(mesh), two_bones);
    REQUIRE(weights.size() == mesh.points.size());
    float last = 1.1F;
    for (std::size_t i = 0; i < weights.size(); i += 4) {
        CHECK(weights[i].sum() == doctest::Approx(1.0F).epsilon(0.001));
        const float first = weights[i].of(0);
        CHECK(first <= last + 0.001F); // Less and less on the way up.
        last = first;
    }
    CHECK(weights.front().of(0) > 0.98F);
    CHECK(weights.back().of(1) > 0.98F);
    CHECK(weights[40].of(0) == doctest::Approx(0.5F).epsilon(0.05)); // At the joint.
    CHECK(weights[44].of(0) > 0.05F);                                // And softly around it.

    // Points at the same place get the same, as in imported models, where faces share nothing.
    Surface loose;
    const Surface whole = surface_of(mesh);
    for (const auto& t : whole.triangles) {
        const auto first = static_cast<std::uint32_t>(loose.points.size());
        for (const std::uint32_t p : t) {
            loose.points.push_back(whole.points[p]);
        }
        loose.triangles.push_back({first, first + 1, first + 2});
    }
    const auto same = automatic_weights(loose, two_bones);
    for (std::size_t t = 0; t < whole.triangles.size(); ++t) {
        for (std::size_t k = 0; k < 3; ++k) {
            CHECK(same[t * 3 + k] == weights[whole.triangles[t].at(k)]);
        }
    }
    CHECK(automatic_weights(whole, {}).front().sum() == 0.0F);
}

TEST_CASE("A bone does not pull at a part beside it") {
    // Two legs that nearly touch. Each belongs to the bone inside it, also where the other one is
    // almost as near.
    PolyMesh legs = bar();
    const auto count = static_cast<std::uint32_t>(legs.points.size());
    const PolyMesh one = bar();
    for (const Vec3 p : one.points) {
        legs.points.push_back(p + Vec3{0.22F, 0.0F, 0.0F});
    }
    for (std::vector<std::uint32_t> face : one.faces) {
        for (std::uint32_t& p : face) {
            p += count;
        }
        legs.faces.push_back(face);
    }
    const std::array<BoneLine, 2> bones{
        {{{}, {0.0F, 2.0F, 0.0F}}, {{0.22F, 0.0F, 0.0F}, {0.22F, 2.0F, 0.0F}}}};
    const auto weights = automatic_weights(surface_of(legs), bones);
    for (std::uint32_t i = 0; i < weights.size(); ++i) {
        CHECK(weights[i].of(i < count ? 0 : 1) > 0.99F);
    }
}

TEST_CASE("Bones bend a mesh") {
    MeshData mesh;
    mesh.vertices = {{{0.0F, 2.0F, 0.0F}, {0.0F, 1.0F, 0.0F}},
                     {{1.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}},
                     {{0.0F, 2.0F, 0.0F}, {0.0F, 1.0F, 0.0F}}};
    std::vector<PointWeights> weights(3);
    weights[0].set(1, 1.0F);
    weights[2].set(0, 0.5F);
    const std::array<Mat4, 2> bones{translation({2.0F, 0.0F, 0.0F}),
                                    rotation(Vec3{0.0F, 0.0F, 1.0F}, radians(90.0F))};
    bend(mesh, weights, bones);
    CHECK(near(mesh.vertices[0].position, {-2.0F, 0.0F, 0.0F}));
    CHECK(near(mesh.vertices[0].normal, {-1.0F, 0.0F, 0.0F}));
    CHECK(near(mesh.vertices[1].position, {1.0F, 0.0F, 0.0F})); // Without weights it stays.
    CHECK(near(mesh.vertices[2].position, {1.0F, 2.0F, 0.0F})); // Half of the way.
}

TEST_CASE("Weights survive modeling") {
    const PolyMesh mesh = bar();
    const auto weights = automatic_weights(surface_of(mesh), two_bones);
    // Moved points keep theirs.
    PolyMesh moved = mesh;
    moved.points[0].x -= 0.5F;
    CHECK(transfer_weights(surface_of(mesh), weights, surface_of(moved)) == weights);
    // A new ring of points gets something in between.
    const auto cut = loop_cut(mesh, Edge(40, 44), 1, 0.5F);
    REQUIRE(cut.ok());
    const auto after = transfer_weights(surface_of(mesh), weights, surface_of(cut.value().mesh));
    REQUIRE(after.size() == mesh.points.size() + 4);
    for (const std::uint32_t p : cut.value().points) {
        CHECK(after[p].of(0) ==
              doctest::Approx((weights[40].of(0) + weights[44].of(0)) * 0.5F).epsilon(0.02));
    }
    // Rounding gives weights for all of its points, which add up as well.
    for (const int levels : {1, 2}) {
        const auto fine = rounded_weights(mesh, weights, levels);
        const PolyMesh round = rounded(mesh, levels);
        REQUIRE(fine.size() == round.points.size());
        for (std::size_t i = 0; i < fine.size(); ++i) {
            CHECK(fine[i].sum() == doctest::Approx(1.0F).epsilon(0.001));
            CHECK((round.points[i].y > 0.5F || fine[i].of(0) > 0.9F));
            CHECK((round.points[i].y < 1.5F || fine[i].of(1) > 0.9F));
        }
    }
}

TEST_CASE("The brush paints weights") {
    const Surface surface = surface_of(bar());
    const Neighbours neighbours(surface);
    CHECK(neighbours.of(40).size() >= 4);
    std::vector<PointWeights> weights = automatic_weights(surface, two_bones);
    const auto before = weights;
    Brush brush{
        .mode = Brush::Mode::Add, .centre = surface.points[80], .radius = 0.35F, .strength = 1.0F};
    CHECK(paint(weights, 0, brush, surface.points, neighbours, {}));
    CHECK(weights[80].of(0) == 1.0F);
    CHECK(weights[0] == before[0]); // Too far away.
    CHECK(weights[76].of(0) < 1.0F);
    CHECK(weights[76].of(0) > before[76].of(0)); // Less towards the rim.

    brush.mode = Brush::Mode::Subtract;
    CHECK(paint(weights, 0, brush, surface.points, neighbours, {}));
    CHECK(weights[80].of(0) == 0.0F);
    // Nothing happens where the brush cannot reach.
    std::vector<bool> reachable(weights.size(), false);
    brush.mode = Brush::Mode::Add;
    const auto now = weights;
    CHECK_FALSE(paint(weights, 0, brush, surface.points, neighbours, reachable));
    CHECK(weights == now);

    brush = {.mode = Brush::Mode::Set,
             .centre = surface.points[40],
             .radius = 0.05F,
             .strength = 1.0F,
             .value = 0.3F};
    CHECK(paint(weights, 1, brush, surface.points, neighbours, {}));
    CHECK(weights[40].of(1) == doctest::Approx(0.3F));

    // Smoothing brings neighbours closer together, and keeps the sum.
    const float step = std::abs(weights[40].of(1) - weights[44].of(1));
    brush = {.mode = Brush::Mode::Smooth,
             .centre = surface.points[40],
             .radius = 1.0F,
             .strength = 1.0F};
    for (int i = 0; i < 5; ++i) {
        CHECK(paint(weights, 1, brush, surface.points, neighbours, {}));
    }
    CHECK(std::abs(weights[40].of(1) - weights[44].of(1)) < step);
    for (const PointWeights& point : weights) {
        CHECK(point.sum() <= 1.0001F);
    }
}

TEST_CASE("Turning a bone bends the object, also if that is stretched") {
    for (const Vec3 scale : {Vec3{1.0F, 1.0F, 1.0F}, Vec3{2.0F, 1.0F, 0.5F}}) {
        CAPTURE(scale.x);
        Rigged rig(scale);
        for (const Mat4& matrix : pose_of(rig.scene, rig.object)) {
            for (std::size_t i = 0; i < 16; ++i) {
                CHECK(matrix.elements.at(i) ==
                      doctest::Approx(Mat4{}.elements.at(i)).epsilon(1e-4));
            }
        }
        Transform local = rig.scene.local(rig.bones[1]);
        local.rotation = local.rotation * axis_angle({1.0F, 0.0F, 0.0F}, radians(90.0F));
        REQUIRE(rig.scene.set_local(rig.bones[1], local));
        const auto& shape = *rig.scene.shape(rig.object);
        SkinnedMesh bent = skinned_mesh_of(shape, *rig.scene.components(rig.object).skin->weights);
        const MeshData rest = bent.mesh;
        bend(bent.mesh, bent.weights, pose_of(rig.scene, rig.object));
        const Mat4 world = rig.scene.world_matrix(rig.object);
        const Vec3 joint = transform_point(world, {0.0F, 1.0F, 0.0F});
        for (std::size_t i = 0; i < rest.vertices.size(); ++i) {
            const Vec3 a = transform_point(world, rest.vertices[i].position);
            const Vec3 b = transform_point(world, bent.mesh.vertices[i].position);
            if (bent.weights[i].of(0) > 0.9995F) {
                CHECK(near(a, b, 0.003F));
            }
            if (bent.weights[i].of(1) > 0.9995F) {
                // Nothing is stretched: the distance to the joint is the same as before.
                CHECK(length(a - joint) == doctest::Approx(length(b - joint)).epsilon(0.002));
                CHECK(length(a - b) > 0.5F);
            }
        }
        // A bone that is gone leaves its points where they are.
        rig.scene.destroy(rig.bones[1]);
        const auto pose = pose_of(rig.scene, rig.object);
        REQUIRE(pose.size() == 2);
        CHECK(pose[1] == Mat4{});
    }
}

TEST_CASE("Ready-made skeletons fit the surface") {
    // A figure with its arms spread: a body, arms and legs.
    Surface figure;
    const auto box = [&](Vec3 low, Vec3 high) {
        for (int i = 0; i < 8; ++i) {
            figure.points.push_back({(i & 1) != 0 ? high.x : low.x, (i & 2) != 0 ? high.y : low.y,
                                     (i & 4) != 0 ? high.z : low.z});
        }
    };
    box({-0.2F, 0.9F, -0.1F}, {0.2F, 1.8F, 0.1F});
    box({0.2F, 1.38F, -0.05F}, {0.9F, 1.48F, 0.05F});
    box({-0.9F, 1.38F, -0.05F}, {-0.2F, 1.48F, 0.05F});
    box({0.05F, 0.0F, -0.1F}, {0.2F, 0.9F, 0.1F});
    box({-0.2F, 0.0F, -0.1F}, {-0.05F, 0.9F, 0.1F});
    for (const Skeleton kind : {Skeleton::Human, Skeleton::Animal, Skeleton::Chain}) {
        const Scene made = make_skeleton(kind, figure, {1.0F, 1.0F, 1.0F}, 5);
        REQUIRE(made.children({}).size() == 1);
        const Entity root = made.children({}).front();
        const auto bones = bones_below(made, root);
        CHECK(bones.size() == (kind == Skeleton::Human ? 19 : kind == Skeleton::Animal ? 14 : 5));
        for (const Entity bone : bones) {
            CAPTURE(made.name(bone));
            const BoneLine line = bone_line(made, root, bone);
            for (const Vec3 end : {line.from, line.to}) {
                CHECK(std::abs(end.x) <= 0.95F);
                CHECK(end.y >= -0.01F);
                CHECK(end.y <= 1.81F);
            }
            CHECK(owner_of(made, bone) == root);
        }
        if (kind != Skeleton::Human) {
            continue;
        }
        const auto find = [&](std::string_view name) {
            return bone_line(made, root, *std::ranges::find_if(bones, [&](Entity bone) {
                                 return made.name(bone) == name;
                             }));
        };
        CHECK(near(find("Hand.L").to, {0.9F, 1.43F, 0.0F}, 0.01F));
        CHECK(near(find("Hand.R").to, {-0.9F, 1.43F, 0.0F}, 0.01F));
        CHECK(near(find("Lower leg.L").to, {0.125F, 0.09F, 0.0F}, 0.02F));
        CHECK(near(find("Upper arm.L").to, find("Lower arm.L").from, 1e-4F));
        CHECK(find("Foot.L").to.z > find("Foot.L").from.z + 0.1F); // Forward.
    }
    // The bones do not inherit the scale of the object.
    const Scene stretched = make_skeleton(Skeleton::Chain, figure, {1.0F, 2.0F, 1.0F}, 1);
    CHECK(stretched.local(stretched.children({}).front()).scale == Vec3{1.0F, 0.5F, 1.0F});
}

TEST_CASE("The object of a bone is found") {
    Rigged rig;
    const Entity root = rig.scene.parent(rig.bones[0]);
    CHECK(owner_of(rig.scene, rig.bones[1]) == rig.object);
    CHECK(owner_of(rig.scene, root) == rig.object);
    CHECK(owner_of(rig.scene, rig.object) == rig.object);
}

TEST_CASE("Skeletons and weights are kept in files") {
    const Rigged rig;
    const auto text = scene_to_text(rig.scene);
    REQUIRE(text.ok());
    const auto read = scene_from_text(text.value());
    if (!read) {
        FAIL(read.error().describe());
    }
    const Entity object = read.value().find(rig.scene.id(rig.object));
    CHECK((read.value().components(object) == rig.scene.components(rig.object)));
    const Entity bone = read.value().find(rig.scene.id(rig.bones[1]));
    CHECK(read.value().components(bone).bone == rig.scene.components(rig.bones[1]).bone);

    const auto with = [](std::string_view skin) {
        return scene_from_text(R"({"format":"nexforge-scene","version":11,"entities":[{"id":)"
                               R"("000000000000000a000000000000000b","name":"A","skin":)" +
                               std::string(skin) + "}]}")
            .ok();
    };
    const std::string bones =
        R"("bones":[{"id":"000000000000000c000000000000000d","rest":[1,0,0,0,0,1,0,0,0,0,1,0]}])";
    CHECK(with("{" + bones + "}"));
    CHECK(with("{" + bones + R"(,"weights":[[0,1],[]]})"));
    CHECK_FALSE(with("{}"));
    CHECK_FALSE(with("{" + bones + R"(,"weights":[[1,1]]})"));   // No such bone.
    CHECK_FALSE(with("{" + bones + R"(,"weights":[[0,1.5]]})")); // Too much.
    CHECK_FALSE(with("{" + bones + R"(,"weights":[[0]]})"));     // Half of a pair.
    CHECK_FALSE(with("{" + bones + R"(,"weights":[[-1,1]]})"));
    CHECK_FALSE(with(R"({"bones":[{"id":"000000000000000c000000000000000d","rest":[0,0,0,0,0,0,)"
                     R"(0,0,0,0,0,0]}]})")); // Flattens everything.
}

TEST_CASE("Files of version 11 stay readable") {
    const auto old =
        load_scene(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data/version_11.nfscene");
    if (!old) {
        FAIL(old.error().describe());
    }
    const Entity flag = old.value().children({}).front();
    const SkinComponent skin = *old.value().components(flag).skin;
    CHECK_FALSE(skin.bend);
    REQUIRE(skin.bones.size() == 1);
    CHECK(skin.bones[0].rest.at(0, 3) == 0.5F);
    REQUIRE(skin.weights->size() == 3);
    CHECK((*skin.weights)[1].of(0) == 0.25F);
    CHECK((*skin.weights)[2].sum() == 0.0F);
    const Entity pole = old.value().children(flag).front();
    CHECK(old.value().components(pole).bone->length == 2.0F);
}
