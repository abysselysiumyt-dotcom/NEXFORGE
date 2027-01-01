// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/rig_editor.hpp"

#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene/shape_mesh.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <ostream>

using namespace nf;
using namespace nf::editor;
using scene::Entity;
using scene::EntityId;

namespace {

bool near(Vec3 a, Vec3 b, float within = 1e-3F) { return length(a - b) < within; }

std::optional<geometry::Surface> surface_of(const scene::Scene& scene, Entity entity) {
    const auto& shape = scene.shape(entity);
    return shape ? std::optional(geometry::surface_of(*scene::modeled(*shape))) : std::nullopt;
}

/// A box of 1 x 2 x 1 m, which stands on the ground, in a scene with a ground.
struct Desk {
    Document document;
    RigEditor rig{surface_of};
    EntityId box;

    explicit Desk(int finer = 3) {
        scene::Components components;
        components.shape.emplace();
        box = document.create("Box", components, {}, {{2.0F, 1.0F, 1.0F}, {}, {1.0F, 2.0F, 1.0F}})
                  .value();
        rig.sync(document);
        for (int i = 0; i < finer; ++i) {
            REQUIRE(rig.refine(document));
            document.end_gesture();
        }
        rig.sync(document);
    }
    const scene::Scene& scene() const { return document.scene(); }
    Entity entity(EntityId id) const { return scene().find(id); }
    EntityId named(std::string_view name) const {
        for (const EntityId id : rig.bones()) {
            if (scene().name(entity(id)) == name) {
                return id;
            }
        }
        return {};
    }
    Vec3 head(EntityId id) const { return transform_point(scene().world_matrix(entity(id)), {}); }
    Vec3 tip(EntityId id) const {
        return transform_point(scene().world_matrix(entity(id)),
                               {0.0F, scene().components(entity(id)).bone->length, 0.0F});
    }
    RigEditor::Joint joint_at(Vec3 place) const {
        for (const RigEditor::Joint& joint : rig.joints(scene())) {
            if (near(joint.place, place)) {
                return joint;
            }
        }
        FAIL("there is no joint");
        return {};
    }
    const std::vector<geometry::PointWeights>& weights() const {
        return *scene().components(entity(box)).skin->weights;
    }
    bool at_rest() const {
        const auto pose = scene::pose_of(scene(), entity(box));
        return std::ranges::all_of(pose, [](const Mat4& m) {
            for (std::size_t i = 0; i < 16; ++i) {
                if (std::abs(m.elements.at(i) - Mat4{}.elements.at(i)) > 1e-3F) {
                    return false;
                }
            }
            return true;
        });
    }
    void select(EntityId id) {
        document.select(id);
        rig.sync(document);
    }
    void turn(EntityId id, Vec3 axis, float degrees) {
        scene::Transform local = scene().local(entity(id));
        local.rotation = local.rotation * axis_angle(axis, radians(degrees));
        REQUIRE(document.set_transform(id, local));
        document.end_gesture();
        rig.sync(document);
    }
};

/// A camera that looks at the box from the front.
ViewportMapping front() {
    const scene::OrbitCamera camera({2.0F, 1.0F, 1.0F}, 6.0F, 0.0F, 0.0F);
    return {camera.view_projection(1.0F),
            camera.position(),
            camera.ray_direction(0.0F, 0.0F, 1.0F),
            scene::OrbitCamera::vertical_fov,
            {},
            {600.0F, 600.0F}};
}

} // namespace

TEST_CASE("An object gets bones, is bound, and then bends") {
    Desk desk;
    CHECK(desk.rig.object() == desk.box);
    CHECK(desk.rig.mode() == RigEditor::Mode::Build);
    CHECK_FALSE(desk.rig.bind(desk.document).ok()); // No bones yet.
    REQUIRE(desk.rig.add_skeleton(desk.document, scene::Skeleton::Chain, 2));
    REQUIRE(desk.rig.bones().size() == 2);
    CHECK_FALSE(desk.rig.add_skeleton(desk.document, scene::Skeleton::Human).ok());
    CHECK(near(desk.head(desk.rig.bones()[0]), {2.0F, 0.0F, 1.0F}));
    CHECK(near(desk.tip(desk.rig.bones()[1]), {2.0F, 2.0F, 1.0F}));
    CHECK_FALSE(desk.rig.set_mode(desk.document, RigEditor::Mode::Pose).ok());

    REQUIRE(desk.rig.bind(desk.document));
    CHECK(desk.rig.bound());
    CHECK(desk.rig.mode() == RigEditor::Mode::Pose);
    CHECK(desk.at_rest());
    CHECK(desk.weights().size() == desk.rig.point_count());

    // The selected entity can be the object, its bones or the root of the skeleton.
    const EntityId upper = desk.rig.bones()[1];
    desk.select(upper);
    CHECK(desk.rig.object() == desk.box);
    CHECK(desk.rig.bone() == upper);
    desk.turn(upper, {1.0F, 0.0F, 0.0F}, 70.0F);
    CHECK_FALSE(desk.at_rest());
    REQUIRE(desk.rig.rest_pose(desk.document));
    CHECK(desk.at_rest());

    // All of it can be undone, step by step.
    while (desk.document.can_undo()) {
        desk.document.undo();
        desk.rig.sync(desk.document);
    }
    CHECK_FALSE(desk.document.scene().find(upper) != Entity{});
    while (desk.document.can_redo()) {
        desk.document.redo();
        desk.rig.sync(desk.document);
    }
    CHECK(desk.at_rest());
    CHECK(desk.rig.bound());
}

TEST_CASE("Bones are added, moved by their joints and removed") {
    Desk desk;
    REQUIRE(desk.rig.add_bone(desk.document)); // The first one brings the skeleton along.
    REQUIRE(desk.rig.bones().size() == 1);
    const EntityId first = desk.rig.bone();
    CHECK(near(desk.tip(first), {2.0F, 2.0F, 1.0F}));
    REQUIRE(desk.rig.add_bone(desk.document, Vec3{3.0F, 2.5F, 1.0F}));
    const EntityId second = desk.rig.bone();
    CHECK(second != first);
    CHECK(near(desk.head(second), {2.0F, 2.0F, 1.0F}));
    CHECK(near(desk.tip(second), {3.0F, 2.5F, 1.0F}));
    REQUIRE(desk.rig.add_bone(desk.document));
    const EntityId third = desk.rig.bone();
    CHECK(desk.scene().name(desk.entity(third)) != desk.scene().name(desk.entity(second)));

    // A joint moves the end of one bone and the beginning of the next. The rest stays.
    CHECK(desk.rig.joints(desk.scene()).size() == 4);
    const Vec3 end = desk.tip(third);
    REQUIRE(
        desk.rig.move_joint(desk.document, desk.joint_at({3.0F, 2.5F, 1.0F}), {2.5F, 3.0F, 1.5F}));
    CHECK(near(desk.head(first), {2.0F, 0.0F, 1.0F}));
    CHECK(near(desk.head(second), {2.0F, 2.0F, 1.0F}));
    CHECK(near(desk.tip(second), {2.5F, 3.0F, 1.5F}));
    CHECK(near(desk.head(third), {2.5F, 3.0F, 1.5F}));
    CHECK(near(desk.tip(third), end));

    // Bones in between leave their children where they are.
    desk.select(second);
    REQUIRE(desk.rig.remove_bone(desk.document));
    CHECK(desk.rig.bones() == std::vector{first, third});
    CHECK(near(desk.head(third), {2.5F, 3.0F, 1.5F}));
    CHECK(near(desk.tip(third), end));
    desk.document.undo();
    desk.rig.sync(desk.document);
    CHECK(desk.rig.bones().size() == 3);

    REQUIRE(desk.rig.bind(desk.document));
    REQUIRE(desk.rig.remove_skeleton(desk.document));
    CHECK(desk.rig.bones().empty());
    CHECK_FALSE(desk.scene().components(desk.entity(desk.box)).skin);
    CHECK(desk.scene().children(desk.entity(desk.box)).empty());
    desk.document.undo();
    desk.rig.sync(desk.document);
    CHECK(desk.rig.bound());
}

TEST_CASE("The skeleton of a bound object can be changed") {
    Desk desk;
    REQUIRE(desk.rig.add_skeleton(desk.document, scene::Skeleton::Chain, 2));
    REQUIRE(desk.rig.bind(desk.document));
    const EntityId lower = desk.rig.bones()[0];
    const EntityId upper = desk.rig.bones()[1];
    desk.turn(upper, {1.0F, 0.0F, 0.0F}, 60.0F);
    const auto weights = desk.weights();

    REQUIRE(desk.rig.set_mode(desk.document, RigEditor::Mode::Build));
    CHECK(near(desk.tip(upper), {2.0F, 2.0F, 1.0F})); // Back at rest.
    CHECK(scene::pose_of(desk.scene(), desk.entity(desk.box)).empty());
    // Moving a joint does not bend the object, before or after.
    REQUIRE(
        desk.rig.move_joint(desk.document, desk.joint_at({2.0F, 1.0F, 1.0F}), {2.0F, 1.4F, 1.0F}));
    desk.select(upper);
    REQUIRE(desk.rig.add_bone(desk.document));
    REQUIRE(desk.rig.set_mode(desk.document, RigEditor::Mode::Pose));
    CHECK(desk.at_rest());
    CHECK((desk.weights() == weights));
    CHECK(desk.scene().components(desk.entity(desk.box)).skin->bones.size() == 3);
    desk.turn(upper, {1.0F, 0.0F, 0.0F}, 90.0F);
    CHECK(near(desk.head(upper), {2.0F, 1.4F, 1.0F}));

    // Without the lower bone, its points stay with the object, and the others keep their bone.
    REQUIRE(desk.rig.rest_pose(desk.document));
    desk.select(lower);
    REQUIRE(desk.rig.remove_bone(desk.document));
    REQUIRE(desk.rig.set_mode(desk.document, RigEditor::Mode::Pose));
    CHECK(desk.at_rest());
    const auto& skin = *desk.scene().components(desk.entity(desk.box)).skin;
    REQUIRE(skin.bones.size() == 2);
    CHECK(skin.bones[0].bone == upper);
    for (std::size_t i = 0; i < weights.size(); ++i) {
        CHECK(desk.weights()[i].of(0) >= weights[i].of(1) - 0.001F);
    }

    // With keys on a bone this would spoil the animation, so it is refused.
    REQUIRE(desk.document.add_keys({upper}, {scene::Channel::Rotation}));
    const Status refused = desk.rig.set_mode(desk.document, RigEditor::Mode::Build);
    REQUIRE_FALSE(refused.ok());
    CHECK(refused.error().message.find("animated") != std::string::npos);
}

TEST_CASE("The right side becomes like the left one") {
    CHECK(other_side("Hand.L") == "Hand.R");
    CHECK(other_side("Hand.R") == "Hand.L");
    CHECK(other_side("Hand").empty());
    CHECK(other_side(".L").empty());

    Desk desk;
    REQUIRE(desk.rig.add_bone(desk.document));
    const EntityId body = desk.rig.bone();
    REQUIRE(desk.rig.add_bone(desk.document, Vec3{2.8F, 1.5F, 1.2F}));
    CHECK_FALSE(desk.rig.mirror_bones(desk.document).ok()); // Nothing has a side yet.
    REQUIRE(desk.document.rename(desk.rig.bone(), "Arm.L"));
    REQUIRE(desk.rig.add_bone(desk.document, Vec3{3.0F, 1.0F, 1.2F}));
    CHECK(desk.scene().name(desk.entity(desk.rig.bone())) == "Arm 2.L");
    REQUIRE(desk.rig.mirror_bones(desk.document));
    CHECK(desk.rig.bones().size() == 5);
    REQUIRE(desk.named("Arm.R").valid());
    CHECK(near(desk.tip(desk.named("Arm.R")), {1.2F, 1.5F, 1.2F}));
    CHECK(near(desk.tip(desk.named("Arm 2.R")), {1.0F, 1.0F, 1.2F}));
    CHECK(desk.scene().id(desk.scene().parent(desk.entity(desk.named("Arm.R")))) == body);

    // Now both sides move together.
    REQUIRE(
        desk.rig.move_joint(desk.document, desk.joint_at({2.8F, 1.5F, 1.2F}), {2.9F, 1.7F, 1.0F}));
    CHECK(near(desk.tip(desk.named("Arm.L")), {2.9F, 1.7F, 1.0F}));
    CHECK(near(desk.tip(desk.named("Arm.R")), {1.1F, 1.7F, 1.0F}));
    CHECK(near(desk.head(desk.named("Arm 2.R")), {1.1F, 1.7F, 1.0F}));
    CHECK(near(desk.tip(desk.named("Arm 2.R")), {1.0F, 1.0F, 1.2F}));
    desk.rig.mirror = false;
    REQUIRE(
        desk.rig.move_joint(desk.document, desk.joint_at({2.9F, 1.7F, 1.0F}), {2.7F, 1.7F, 1.0F}));
    CHECK(near(desk.tip(desk.named("Arm.R")), {1.1F, 1.7F, 1.0F}));
    // Mirroring again updates the bones that are there.
    REQUIRE(desk.rig.mirror_bones(desk.document));
    CHECK(desk.rig.bones().size() == 5);
    CHECK(near(desk.tip(desk.named("Arm.R")), {1.3F, 1.7F, 1.0F}));
}

TEST_CASE("Painting changes weights on both sides, in one step for each stroke") {
    Desk desk;
    REQUIRE(desk.rig.add_bone(desk.document));
    REQUIRE(desk.rig.add_bone(desk.document, Vec3{2.5F, 1.5F, 1.0F}));
    REQUIRE(desk.document.rename(desk.rig.bone(), "Arm.L"));
    REQUIRE(desk.rig.mirror_bones(desk.document));
    REQUIRE(desk.rig.bind(desk.document));
    const ViewportMapping view = front();
    using Mode = geometry::Brush::Mode;
    CHECK_FALSE(desk.rig.begin_stroke(desk.document, view, {2.4F, 0.3F, 1.5F}, Mode::Add).ok());
    REQUIRE(desk.rig.set_mode(desk.document, RigEditor::Mode::Paint));
    desk.select(desk.named("Arm.L"));
    CHECK(desk.rig.mode() == RigEditor::Mode::Paint);
    desk.document.end_gesture();

    const auto weight = [&](Vec3 world, std::string_view bone) {
        // Of the point that is nearest.
        const Entity box = desk.entity(desk.box);
        const auto surface = *surface_of(desk.scene(), box);
        const Mat4 place = desk.scene().world_matrix(box);
        std::size_t best = 0;
        for (std::size_t i = 0; i < surface.points.size(); ++i) {
            const auto away = [&](std::size_t k) {
                return length(transform_point(place, surface.points[k]) - world);
            };
            best = away(i) < away(best) ? i : best;
        }
        const auto& bones = desk.scene().components(box).skin->bones;
        const auto number =
            std::ranges::find(bones, desk.named(bone), &scene::SkinComponent::Bone::bone);
        return desk.weights()[best].of(static_cast<std::uint32_t>(number - bones.begin()));
    };
    const Vec3 spot{2.375F, 0.25F, 1.5F};
    const Vec3 opposite{1.625F, 0.25F, 1.5F};
    const auto before = desk.weights();
    const float first = weight(spot, "Arm.L");
    CHECK(first < 0.3F);
    desk.rig.strength = 1.0F;
    REQUIRE(desk.rig.begin_stroke(desk.document, view, spot, Mode::Add));
    REQUIRE(desk.rig.stroke(desk.document, view, spot + Vec3{0.0F, 0.5F, 0.0F}));
    REQUIRE(desk.rig.stroke(desk.document, view, spot + Vec3{0.0F, 0.9F, 0.0F}));
    desk.rig.end_stroke();
    desk.document.end_gesture();
    CHECK(weight(spot, "Arm.L") > 0.9F);
    CHECK(weight(spot + Vec3{0.0F, 0.5F, 0.0F}, "Arm.L") > 0.9F); // Along the way too.
    CHECK(weight(opposite, "Arm.R") == doctest::Approx(weight(spot, "Arm.L")));
    CHECK(weight({2.375F, 0.25F, 0.5F}, "Arm.L") < 0.5F); // Not on the back.
    CHECK(desk.rig.bone() == desk.named("Arm.L"));        // Still selected.

    desk.document.undo(); // One step for the whole stroke. This selects the object.
    desk.rig.sync(desk.document);
    CHECK((desk.weights() == before));
    CHECK(desk.rig.bone() == desk.named("Arm.L"));
    CHECK(desk.rig.mode() == RigEditor::Mode::Paint);

    desk.rig.mirror = false;
    desk.rig.through = true;
    REQUIRE(desk.rig.begin_stroke(desk.document, view, spot, Mode::Add));
    desk.rig.end_stroke();
    desk.document.end_gesture();
    CHECK(weight(spot, "Arm.L") > 0.9F);
    CHECK(weight(opposite, "Arm.R") < 0.5F);
    REQUIRE(desk.rig.smooth_all(desk.document));
    CHECK(weight(spot, "Arm.L") < 0.95F);
    for (const auto& point : desk.weights()) {
        CHECK(point.sum() <= 1.001F);
    }
}

TEST_CASE("Copies and modeled shapes keep their bones") {
    Desk desk;
    REQUIRE(desk.rig.add_skeleton(desk.document, scene::Skeleton::Chain, 2));
    REQUIRE(desk.rig.bind(desk.document));
    const auto copy = desk.document.duplicate(desk.box);
    REQUIRE(copy.ok());
    const Entity twin = desk.entity(copy.value());
    const auto own = scene::bones_below(desk.scene(), twin);
    const auto& skin = *desk.scene().components(twin).skin;
    REQUIRE(own.size() == 2);
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(skin.bones[i].bone == desk.scene().id(own[i])); // And not those of the original.
    }
    desk.select(desk.box);
    desk.document.end_gesture();

    const auto cut = geometry::loop_cut(
        *desk.scene().shape(desk.entity(desk.box))->mesh,
        geometry::EdgeMap(*desk.scene().shape(desk.entity(desk.box))->mesh).all().front().edge, 1,
        0.5F);
    REQUIRE(cut.ok());
    REQUIRE(desk.document.set_mesh(desk.box, scene::MeshRef(cut.value().mesh), "Loop cut"));
    CHECK(desk.weights().size() == cut.value().mesh.points.size());
    for (const auto& point : desk.weights()) {
        CHECK(point.sum() > 0.99F);
    }
    desk.document.undo();
    desk.rig.sync(desk.document);
    CHECK(desk.weights().size() == desk.rig.point_count());
}

TEST_CASE("Several changes are one step, and a wrong one changes nothing") {
    Document document;
    const auto before = document.scene().size();
    const EntityId cube = document.scene().id(document.scene().children({})[1]);
    SceneEdit edit;
    const EntityId parent = EntityId::generate();
    const EntityId child = EntityId::generate();
    edit.create.push_back({parent, {}, "Parent", {}, {}});
    edit.create.push_back({child, parent, "Child", {}, {}});
    edit.destroy.push_back(cube);
    REQUIRE(document.apply(edit, "Swap"));
    CHECK(document.scene().size() == before + 1);
    CHECK(document.scene().parent(document.scene().find(child)) == document.scene().find(parent));
    CHECK(document.undo_label() == "Swap");
    document.undo();
    CHECK(document.scene().size() == before);
    CHECK(document.scene().find(cube) != Entity{});

    edit.change.push_back({child, {{}, {0.0F, 0.0F, 0.0F, 5.0F}}, {}}); // No rotation.
    const auto revision = document.revision();
    CHECK_FALSE(document.apply(edit, "Broken").ok());
    CHECK(document.scene().size() == before);
    CHECK(document.scene().find(cube) != Entity{});
    CHECK(document.revision() == revision);
}
