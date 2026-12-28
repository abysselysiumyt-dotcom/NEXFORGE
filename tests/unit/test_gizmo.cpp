// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/gizmo.hpp"
#include "nexforge/scene/orbit_camera.hpp"

#include <doctest/doctest.h>

#include <cmath>

using namespace nf;
using editor::Axes;
using editor::Gizmo;
using editor::Pointer;
using editor::Tool;
using editor::ViewportMapping;
using scene::EntityId;
using scene::Transform;
using Grip = Gizmo::Handle;

namespace {

/// A document with one selected cube, and a mouse to drag the handles with.
struct Workbench {
    editor::Document document;
    EntityId cube;
    Gizmo gizmo;
    scene::OrbitCamera camera{{0, 0.5F, 0}, 6.0F, 0.6F, 0.5F};
    Vec2 size{900, 600};

    Workbench() {
        document.scene().visit([&](scene::Entity entity, const Mat4&) {
            if (document.scene().name(entity) == "Cube") {
                cube = document.scene().id(entity);
            }
        });
        document.select(cube);
    }

    [[nodiscard]] ViewportMapping mapping() const {
        const float aspect = size.x / size.y;
        return {
            camera.view_projection(aspect),   camera.position(), camera.ray_direction(0, 0, aspect),
            scene::OrbitCamera::vertical_fov, {100, 50},         size};
    }
    [[nodiscard]] Pointer pointer(Vec2 p) const {
        const float x = (p.x - 100) / size.x * 2 - 1;
        const float y = (p.y - 50) / size.y * 2 - 1;
        return {p, {camera.position(), camera.ray_direction(x, y, size.x / size.y)}};
    }
    [[nodiscard]] Transform local(EntityId id) const {
        return document.scene().local(document.scene().find(id));
    }
    [[nodiscard]] Vec3 world(EntityId id) const {
        return transform_point(document.scene().world_matrix(document.scene().find(id)), {});
    }
    /// A place on this handle where the mouse can grab it.
    [[nodiscard]] std::optional<Vec2> grab(Grip handle) const {
        for (const auto& part : gizmo.parts()) {
            if (part.handle != handle) {
                continue;
            }
            Vec2 p{};
            if (part.filled) {
                for (const Vec2 corner : part.points) {
                    p = {p.x + corner.x / 4, p.y + corner.y / 4};
                }
                return p;
            }
            // At the end of a line, or near the middle of a ring where no other is.
            const std::size_t count = part.points.size();
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t at = count == 2 ? 1 - i : (count / 2 + i) % count;
                if (gizmo.handle_at(part.points[at]) == handle) {
                    return part.points[at];
                }
            }
        }
        return std::nullopt;
    }
    /// Drags in several moves, as a real mouse does. Returns false if the handle is not
    /// there from this side.
    bool drag(Grip handle, Vec2 offset, bool snap = false) {
        gizmo.update(document, mapping());
        const auto from = grab(handle);
        if (!from || gizmo.handle_at(*from) != handle) {
            return false;
        }
        REQUIRE(gizmo.begin(document, handle, pointer(*from)));
        for (int i = 1; i <= 5; ++i) {
            const float part = static_cast<float>(i) / 5.0F;
            const auto changes =
                gizmo.drag(pointer({from->x + offset.x * part, from->y + offset.y * part}), snap);
            if (!changes.empty()) {
                REQUIRE(document.set_transforms(changes).ok());
            }
            gizmo.update(document, mapping());
        }
        gizmo.end();
        document.end_gesture();
        return true;
    }
};

float component(Vec3 v, std::size_t i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

} // namespace

TEST_CASE("Dragging a move handle changes only that coordinate, from any side") {
    int tested = 0;
    for (float yaw = 0.0F; yaw < 6.2F; yaw += 0.7F) {
        for (const float pitch : {-1.2F, -0.3F, 0.4F, 1.3F}) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                Workbench bench;
                bench.camera = scene::OrbitCamera({0, 0.5F, 0}, 6.0F, yaw, pitch);
                const Transform before = bench.local(bench.cube);
                if (!bench.drag(static_cast<Grip>(axis + 1), {40, -30})) {
                    continue; // This axis points at the viewer.
                }
                ++tested;
                const Transform after = bench.local(bench.cube);
                for (std::size_t i = 0; i < 3; ++i) {
                    const float change =
                        component(after.position, i) - component(before.position, i);
                    CHECK((change != 0.0F) == (i == axis));
                    CHECK(std::abs(change) < 20.0F);
                }
                CHECK(after.rotation == before.rotation);
                CHECK(after.scale == before.scale);
                bench.document.undo();
                CHECK(bench.local(bench.cube) == before);
                CHECK_FALSE(bench.document.can_undo()); // The whole drag was one step.
            }
        }
    }
    CHECK(tested > 80);
}

TEST_CASE("The dragged handle stays under the mouse") {
    Workbench bench;
    for (const Grip handle : {Grip::X, Grip::Y, Grip::Z}) {
        bench.gizmo.update(bench.document, bench.mapping());
        const Vec2 from = *bench.grab(handle);
        // Straight along the handle on the screen.
        const Vec2 centre = *bench.mapping().to_screen(bench.world(bench.cube));
        const Vec2 offset{(from.x - centre.x) * 0.5F, (from.y - centre.y) * 0.5F};
        REQUIRE(bench.drag(handle, offset));
        const Vec2 moved = *bench.mapping().to_screen(bench.world(bench.cube));
        // Perspective changes the length a little, but not the direction.
        const float along = (moved.x - centre.x) * offset.x + (moved.y - centre.y) * offset.y;
        const float across = (moved.x - centre.x) * offset.y - (moved.y - centre.y) * offset.x;
        const float squared = offset.x * offset.x + offset.y * offset.y;
        CHECK(along / squared == doctest::Approx(1.0).epsilon(0.25));
        CHECK(std::abs(across / squared) < 0.02F);
        bench.document.undo();
    }
}

TEST_CASE("Plane handles move in two directions and keep the third") {
    Workbench bench;
    for (std::size_t normal = 0; normal < 3; ++normal) {
        const Vec3 before = bench.local(bench.cube).position;
        REQUIRE(bench.drag(static_cast<Grip>(normal + 4), {25, 35}));
        const Vec3 after = bench.local(bench.cube).position;
        for (std::size_t i = 0; i < 3; ++i) {
            CHECK((component(after, i) == component(before, i)) == (i == normal));
        }
        bench.document.undo();
    }
}

TEST_CASE("Snapping moves in whole steps") {
    Workbench bench;
    REQUIRE(bench.drag(Grip::X, {90, 20}, true));
    const float x = bench.local(bench.cube).position.x;
    CHECK(x != 0.0F);
    CHECK(x / Gizmo::move_step == std::round(x / Gizmo::move_step));

    bench.gizmo.tool = Tool::Rotate;
    REQUIRE(bench.drag(Grip::Y, {60, 5}, true));
    const float angle = euler_from_quat(bench.local(bench.cube).rotation).y / Gizmo::rotate_step;
    CHECK(std::abs(angle) > 0.5F);
    CHECK(angle == doctest::Approx(std::round(angle)));

    bench.gizmo.tool = Tool::Scale;
    REQUIRE(bench.drag(Grip::All, {33, 0}, true));
    CHECK(bench.local(bench.cube).scale.x == doctest::Approx(1.4));
}

TEST_CASE("Rotating turns around the chosen axis only, from any side") {
    int tested = 0;
    for (float yaw = 0.1F; yaw < 6.2F; yaw += 0.9F) {
        for (const float pitch : {-0.9F, 0.0F, 0.05F, 0.8F}) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                Workbench bench;
                bench.camera = scene::OrbitCamera({0, 0.5F, 0}, 6.0F, yaw, pitch);
                bench.gizmo.tool = Tool::Rotate;
                if (!bench.drag(static_cast<Grip>(axis + 1), {17, 23})) {
                    continue;
                }
                ++tested;
                const Transform after = bench.local(bench.cube);
                // The axis itself does not move when turning around it.
                const Vec3 a{axis == 0 ? 1.0F : 0, axis == 1 ? 1.0F : 0, axis == 2 ? 1.0F : 0};
                CHECK(length(transform_direction(rotation(after.rotation), a) - a) < 1e-4F);
                CHECK(after.position == Vec3{0, 0.5F, 0});
                CHECK(after.scale == Vec3{1, 1, 1});
            }
        }
    }
    CHECK(tested > 60);
}

TEST_CASE("Scaling changes the chosen axis only, or all evenly, and never flips") {
    Workbench bench;
    bench.gizmo.tool = Tool::Scale;
    REQUIRE(bench.drag(Grip::Y, {0, -45}));
    CHECK(bench.local(bench.cube).scale.y > 1.2F);
    CHECK(bench.local(bench.cube).scale.x == 1.0F);
    REQUIRE(bench.drag(Grip::Y, {0, 500}));
    CHECK(bench.local(bench.cube).scale.y > 0.0F);
    bench.document.undo();
    bench.document.undo();
    REQUIRE(bench.drag(Grip::All, {45, -45}));
    CHECK(bench.local(bench.cube).scale.x == doctest::Approx(2.0));
    CHECK(bench.local(bench.cube).scale == Vec3{2, 2, 2});
}

TEST_CASE("Local axes follow the object") {
    Workbench bench;
    const Quat turn = axis_angle({0, 1, 0}, radians(30.0F));
    REQUIRE(bench.document.set_transform(bench.cube, {{0, 0.5F, 0}, turn, {1, 1, 1}}).ok());
    bench.document.end_gesture();
    bench.gizmo.axes = Axes::Local;
    REQUIRE(bench.drag(Grip::X, {50, 10}));
    const Vec3 offset = bench.local(bench.cube).position - Vec3{0, 0.5F, 0};
    const Vec3 local_x = transform_direction(rotation(turn), {1, 0, 0});
    CHECK(length(offset) > 0.1F);
    CHECK(length(cross(normalise(offset), local_x)) < 1e-4F);
}

TEST_CASE("Tools work in the world, below turned, scaled and mirrored parents") {
    for (const Vec3 scale : {Vec3{2, 2, 2}, Vec3{-1, 1, 1}, Vec3{0.5F, 0.5F, 0.5F}}) {
        CAPTURE(scale.x);
        Workbench bench;
        const EntityId parent = bench.document.create("Parent", std::nullopt).value();
        REQUIRE(
            bench.document
                .set_transform(parent, {{1, 0, -1}, quat_from_euler({0.4F, 1.0F, -0.3F}), scale})
                .ok());
        REQUIRE(bench.document.reparent(bench.cube, parent).ok());
        bench.document.end_gesture();

        const Vec3 before = bench.world(bench.cube);
        REQUIRE(bench.drag(Grip::X, {60, 10}));
        const Vec3 offset = bench.world(bench.cube) - before;
        CHECK(std::abs(offset.x) > 0.1F);
        CHECK(std::abs(offset.y) < 1e-4F);
        CHECK(std::abs(offset.z) < 1e-4F);

        const auto entity = bench.document.scene().find(bench.cube);
        const Mat4 world_before = bench.document.scene().world_matrix(entity);
        bench.gizmo.tool = Tool::Rotate;
        REQUIRE(bench.drag(Grip::Y, {30, 5}));
        const Mat4 world_after = bench.document.scene().world_matrix(entity);
        // Turning around the world's Y axis keeps the height of every point.
        for (const Vec3 p : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{1, 1, 1}}) {
            CHECK(transform_point(world_after, p).y ==
                  doctest::Approx(transform_point(world_before, p).y).epsilon(1e-3));
        }
        CHECK(length(transform_direction(world_after, {1, 0, 0}) -
                     transform_direction(world_before, {1, 0, 0})) > 0.05F);
    }
}

TEST_CASE("Several objects turn around the last one selected, and keep their distances") {
    Workbench bench;
    const EntityId other =
        bench.document.create("Other", scene::ShapeComponent{}, {}, {{2, 0.5F, 1}, {}, {1, 1, 1}})
            .value();
    bench.document.select(other);
    bench.document.toggle_selected(bench.cube);
    bench.document.end_gesture();
    const float distance = length(bench.world(other) - bench.world(bench.cube));
    bench.gizmo.tool = Tool::Rotate;
    REQUIRE(bench.drag(Grip::Y, {50, 5}));
    CHECK(bench.world(bench.cube) == Vec3{0, 0.5F, 0});
    CHECK(length(bench.world(other) - Vec3{2, 0.5F, 1}) > 0.1F);
    CHECK(bench.world(other).y == doctest::Approx(0.5));
    CHECK(length(bench.world(other) - bench.world(bench.cube)) == doctest::Approx(distance));
    CHECK(bench.local(other).rotation == bench.local(bench.cube).rotation);
    bench.document.undo();
    CHECK(bench.world(other) == Vec3{2, 0.5F, 1});
}

TEST_CASE("There are no handles without a selection, or behind the camera") {
    Workbench bench;
    bench.document.select({});
    bench.gizmo.update(bench.document, bench.mapping());
    CHECK_FALSE(bench.gizmo.visible());
    CHECK(bench.gizmo.handle_at({550, 350}) == Grip::None);
    CHECK_FALSE(bench.gizmo.begin(bench.document, Grip::X, bench.pointer({550, 350})));

    bench.document.select(bench.cube);
    bench.camera.set_target({0, 0.5F, 100});
    bench.camera = scene::OrbitCamera({0, 0.5F, 100}, 6.0F, radians(180.0F), 0.0F);
    bench.gizmo.update(bench.document, bench.mapping());
    CHECK_FALSE(bench.gizmo.visible());
}
