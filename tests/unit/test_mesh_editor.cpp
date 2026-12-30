// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/mesh_editor.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene/shape_mesh.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace nf;
using doctest::Approx;
using editor::Document;
using editor::MeshEditor;
using editor::Pointer;
using editor::ViewportMapping;
using Element = MeshEditor::Element;
using Tool = MeshEditor::Tool;
using Action = MeshEditor::Action;

namespace {

/// A person at the screen who models the cube of a new scene.
struct Modeler {
    Document document;
    scene::EntityId cube;
    MeshEditor editor;
    scene::OrbitCamera camera{{0, 0.5F, 0}, 5.0F, radians(30.0F), radians(25.0F)};

    Modeler() {
        document.scene().visit([&](scene::Entity e, const Mat4&) {
            cube = document.scene().name(e) == "Cube" ? document.scene().id(e) : cube;
        });
        document.select(cube);
        REQUIRE(editor.enter(document, cube).ok());
    }
    [[nodiscard]] ViewportMapping mapping() const {
        return {
            camera.view_projection(1.5F),     camera.position(), camera.ray_direction(0, 0, 1.5F),
            scene::OrbitCamera::vertical_fov, {100, 50},         {1200, 800}};
    }
    [[nodiscard]] Pointer at(Vec2 p) const {
        const float x = (p.x - 100.0F) / 1200.0F * 2.0F - 1.0F;
        const float y = (p.y - 50.0F) / 800.0F * 2.0F - 1.0F;
        return {p, {camera.position(), camera.ray_direction(x, y, 1.5F)}};
    }
    [[nodiscard]] Pointer over(Vec3 place) const {
        const auto on_screen = mapping().to_screen(place);
        REQUIRE(on_screen.has_value()); // Not behind the camera.
        return at(*on_screen);
    }
    void click(Vec3 place, bool add = false, bool loop = false) {
        editor.click(mapping(), over(place), add, loop);
    }
    void drag(Tool tool, Vec3 from, Vec3 to, bool snap = false) {
        REQUIRE(editor.begin(document, tool, mapping(), over(from)).ok());
        for (int i = 1; i <= 5; ++i) {
            const auto t = static_cast<float>(i) / 5.0F;
            editor.update(document, mapping(), over(from * (1.0F - t) + to * t), snap);
        }
    }
    void type(const std::string& text) {
        for (const char c : text) {
            editor.type(c);
        }
        editor.update(document, mapping(), over({0, 0.5F, 0}), false);
    }
    [[nodiscard]] const scene::ShapeComponent& shape() const {
        return *document.scene().shape(document.scene().find(cube));
    }
    /// The highest point in the world.
    [[nodiscard]] float top() const {
        float most = -100.0F;
        for (const Vec3 p : editor.mesh().points) {
            most = std::max(most, transform_point(editor.world(), p).y);
        }
        return most;
    }
};

constexpr Vec3 top_of_cube{0, 1, 0};
constexpr Vec3 front{0, 0.5F, 0.5F};
constexpr Vec3 side{0.5F, 0.5F, 0};

} // namespace

TEST_CASE("Clicking selects faces, edges and points that can be seen") {
    Modeler m;
    CHECK_FALSE(m.editor.any_selected());
    m.click(top_of_cube);
    CHECK(m.editor.faces().size() == 1);
    CHECK(m.editor.points().size() == 4);
    CHECK(m.editor.centre().y == Approx(1.0F));
    m.click(front, true);
    CHECK(m.editor.faces().size() == 2);
    m.click(front, true); // Takes it away again.
    CHECK(m.editor.faces().size() == 1);
    m.click({-3, 0, -3}); // Nothing is there.
    CHECK_FALSE(m.editor.any_selected());

    m.editor.set_element(Element::Edge);
    m.click({0, 1, 0.5F});
    CHECK(m.editor.selected_edges().size() == 1);
    CHECK(m.editor.points().size() == 2);
    m.editor.set_element(Element::Point);
    CHECK(m.editor.points().size() == 2); // Kept.
    m.click({0.5F, 1, 0.5F});
    CHECK(m.editor.points().size() == 1);
    // The corner at the far bottom is behind the cube.
    const Vec3 hidden{-0.5F, 0, -0.5F};
    m.click(hidden);
    CHECK(m.editor.points().empty());
    m.editor.see_through = true;
    m.click(hidden);
    CHECK(m.editor.points().size() == 1);
}

TEST_CASE("Boxes, all, none, inverted and whole lines") {
    Modeler m;
    m.editor.select_all();
    CHECK(m.editor.faces().size() == 6);
    m.editor.invert_selection();
    CHECK_FALSE(m.editor.any_selected());
    m.editor.set_element(Element::Point);
    m.editor.select_box(m.mapping(), {100, 50}, {1300, 850}, false);
    CHECK(m.editor.points().size() == 7); // One of eight corners is hidden.
    m.editor.select_box(m.mapping(), {100, 50}, {110, 60}, true);
    CHECK(m.editor.points().size() == 7);
    m.editor.select_nothing();
    m.click({0.5F, 1, 0.5F});
    m.editor.select_connected();
    CHECK(m.editor.points().size() == 8);
    // Around the middle of a cube that was cut.
    m.editor.select_nothing();
    REQUIRE(
        m.editor.begin(m.document, Tool::LoopCut, m.mapping(), m.over({0.5F, 0.5F, 0.5F})).ok());
    m.editor.update(m.document, m.mapping(), m.over({0.5F, 0.5F, 0.5F}), false);
    CHECK(m.editor.preview().size() == 4);
    m.editor.confirm(m.document);
    CHECK(m.editor.points().size() == 4);
    m.editor.set_element(Element::Edge);
    m.editor.select_nothing();
    m.click({0, 0.5F, 0.5F}, false, true);
    CHECK(m.editor.selected_edges().size() == 4);
}

TEST_CASE("Extruding follows the mouse and is one step to undo") {
    Modeler m;
    m.click(top_of_cube);
    CHECK(m.shape().shape == scene::Shape::Cube); // Nothing has changed so far.
    m.drag(Tool::Extrude, top_of_cube, {0, 1.6F, 0});
    m.editor.confirm(m.document);
    CHECK(m.shape().shape == scene::Shape::Custom);
    CHECK(m.top() == Approx(1.6F).epsilon(0.03));
    CHECK(m.editor.mesh().points.size() == 12);
    CHECK(m.editor.faces().size() == 1);
    CHECK(m.document.undo_label() == "Extrude");
    m.document.undo();
    m.editor.sync(m.document);
    CHECK_FALSE(m.document.can_undo());
    CHECK(m.shape().shape == scene::Shape::Cube);
    CHECK(m.editor.faces().size() == 1); // The top is selected again.
    CHECK(m.editor.centre().y == Approx(1.0F));
    m.document.redo();
    m.editor.sync(m.document);
    CHECK(m.top() == Approx(1.6F).epsilon(0.03));
    CHECK(m.editor.centre().y == Approx(1.6F).epsilon(0.03));
}

TEST_CASE("Cancelling leaves no trace") {
    Modeler m;
    m.click(top_of_cube);
    for (const Tool tool : {Tool::Move, Tool::Turn, Tool::Resize, Tool::Extrude, Tool::Inset,
                            Tool::Bevel, Tool::LoopCut}) {
        m.drag(tool, side, {0.3F, 1.4F, 0.2F});
        m.editor.cancel(m.document);
        CHECK(m.editor.running() == Tool::None);
        CHECK_FALSE(m.document.can_undo());
        CHECK_FALSE(m.document.can_redo());
        CHECK(m.shape().shape == scene::Shape::Cube);
        CHECK(m.editor.faces().size() == 1);
        CHECK(m.editor.mesh().points.size() == 8);
    }
}

TEST_CASE("Typed numbers and axes are exact") {
    Modeler m;
    m.click(top_of_cube);
    m.drag(Tool::Extrude, top_of_cube, {0, 1.2F, 0});
    m.type("0.25");
    CHECK(m.editor.describe().find("0.250") != std::string::npos);
    m.editor.confirm(m.document);
    CHECK(m.top() == Approx(1.25F));
    m.drag(Tool::Move, top_of_cube, {0, 1.2F, 0});
    m.editor.lock_axis(1);
    m.type("-.5");
    m.editor.confirm(m.document);
    CHECK(m.editor.centre().y == Approx(0.75F));
    m.drag(Tool::Move, top_of_cube, {0, 1.2F, 0});
    m.editor.lock_axis(0);
    m.type("2-"); // The minus may come later.
    m.editor.confirm(m.document);
    CHECK(m.editor.centre().x == Approx(-2.0F));
    CHECK(m.editor.centre().y == Approx(0.75F));
    m.drag(Tool::Resize, top_of_cube, {0, 1.2F, 0});
    m.type("3");
    m.editor.erase_typed();
    m.type("0.5");
    m.editor.confirm(m.document);
    float widest = 0.0F;
    for (const auto p : m.editor.points()) {
        widest = std::max(
            widest,
            std::abs(transform_point(m.editor.world(), m.editor.mesh().points[p]).x + 2.0F));
    }
    CHECK(widest == Approx(0.25F));
    m.drag(Tool::Turn, top_of_cube, {0, 1.2F, 0});
    m.editor.lock_axis(1);
    m.type("45");
    m.editor.confirm(m.document);
    widest = 0.0F;
    for (const auto p : m.editor.points()) {
        widest = std::max(
            widest,
            std::abs(transform_point(m.editor.world(), m.editor.mesh().points[p]).x + 2.0F));
    }
    CHECK(widest == Approx(0.25F * std::sqrt(2.0F)));
}

TEST_CASE("Modeling works in a turned, mirrored and stretched object") {
    Modeler m;
    REQUIRE(m.document
                .set_transform(m.cube, {{1, 0.5F, -1},
                                        axis_angle(normalise(Vec3{1, 2, 0}), 0.7F),
                                        {-2.0F, 1.0F, 0.5F}})
                .ok());
    m.editor.sync(m.document);
    for (std::uint32_t f = 0; f < 6; ++f) {
        m.editor.select_nothing();
        const Vec3 middle =
            transform_point(m.editor.world(), geometry::face_centre(m.editor.mesh(), f));
        m.editor.see_through = false;
        if (!m.editor.visible(m.mapping()).faces[f]) {
            continue;
        }
        m.click(middle);
        REQUIRE(m.editor.faces() == geometry::FaceSet{f});
        m.drag(Tool::Extrude, middle, middle);
        m.type("0.5");
        m.editor.confirm(m.document);
        // Half a metre away in the world, however the object is stretched.
        CHECK(length(m.editor.centre() - middle) == Approx(0.5F).epsilon(0.001));
        // And outwards: farther from the middle of the object.
        const Vec3 heart = transform_point(m.editor.world(), {});
        CHECK(length(m.editor.centre() - heart) > length(middle - heart));
        m.document.undo();
        m.editor.sync(m.document);
    }
}

TEST_CASE("Handles change what is selected") {
    Modeler m;
    m.click(top_of_cube);
    REQUIRE(m.editor.begin(m.document, Tool::Handles, m.mapping(), m.over(top_of_cube)).ok());
    m.editor.transform(m.document, translation({0, 0.2F, 0}));
    m.editor.transform(m.document, translation({0, 0.5F, 0})); // From the start, not on top.
    m.editor.confirm(m.document);
    CHECK(m.top() == Approx(1.5F));
    m.document.undo();
    CHECK_FALSE(m.document.can_undo());
}

TEST_CASE("Tools that do not fit say why and change nothing") {
    Modeler m;
    CHECK_FALSE(m.editor.begin(m.document, Tool::Extrude, m.mapping(), m.over(side)).ok());
    CHECK_FALSE(m.editor.begin(m.document, Tool::Move, m.mapping(), m.over(side)).ok());
    CHECK_FALSE(m.editor.begin(m.document, Tool::Bevel, m.mapping(), m.over(side)).ok());
    CHECK_FALSE(m.editor.apply(m.document, Action::Merge).ok());
    m.editor.select_all();
    CHECK_FALSE(m.editor.apply(m.document, Action::Delete).ok());
    CHECK_FALSE(m.editor.begin(m.document, Tool::Extrude, m.mapping(), m.over(side)).ok());
    CHECK(m.editor.running() == Tool::None);
    CHECK_FALSE(m.document.can_undo());

    MeshEditor other;
    scene::EntityId sky;
    m.document.scene().visit([&](scene::Entity e, const Mat4&) {
        sky = m.document.scene().name(e) == "Sky" ? m.document.scene().id(e) : sky;
    });
    CHECK_FALSE(other.enter(m.document, sky).ok());
    CHECK_FALSE(other.enter(m.document, {}).ok());
    CHECK_FALSE(other.active());
}

TEST_CASE("Deleting the object or its shape ends modeling") {
    Modeler m;
    m.click(top_of_cube);
    REQUIRE(m.document.destroy(m.cube).ok());
    m.editor.sync(m.document);
    CHECK_FALSE(m.editor.active());
    m.document.undo();
    REQUIRE(m.editor.enter(m.document, m.cube).ok());
    // Undo while a tool runs.
    m.click(top_of_cube);
    REQUIRE(m.editor.apply(m.document, Action::Subdivide).ok());
    m.click(front);
    m.drag(Tool::Move, front, side);
    m.document.undo();
    m.document.undo();
    m.editor.sync(m.document);
    CHECK(m.editor.running() == Tool::None);
    CHECK(m.editor.mesh().points.size() == 8);
}

TEST_CASE("Slanted faces of stretched objects are pulled straight out") {
    Modeler m;
    REQUIRE(m.document.set_mesh(m.cube, scene::MeshRef(geometry::poly_cone(8)), "Cone").ok());
    REQUIRE(m.document.set_transform(m.cube, {{0, 1, 0}, {}, {1, 3, 1}}).ok());
    m.editor.sync(m.document);
    m.click({0, 1, 0.25F}); // The slope that looks at the viewer.
    REQUIRE(m.editor.faces().size() == 1);
    const auto& face = m.editor.mesh().faces[*m.editor.faces().begin()];
    const auto corner = [&](std::size_t i) {
        return transform_point(m.editor.world(), m.editor.mesh().points[face[i]]);
    };
    const Vec3 normal = normalise(cross(corner(1) - corner(0), corner(2) - corner(0)));
    const Vec3 before = m.editor.centre();
    m.drag(Tool::Extrude, before, before);
    m.type("1");
    m.editor.confirm(m.document);
    CHECK(length(m.editor.centre() - before - normal) < 1e-3F);
}

TEST_CASE("What is behind another part of the same shape cannot be clicked") {
    Modeler m;
    // Two cubes in one mesh, one behind the other as seen by the camera.
    geometry::PolyMesh two = geometry::poly_cube();
    const Vec3 away = normalise(Vec3{0, 0.5F, 0} - m.camera.position()) * 3.0F;
    for (const Vec3 p : geometry::poly_cube().points) {
        two.points.push_back(p * 0.3F + away);
    }
    for (auto face : geometry::poly_cube().faces) {
        for (auto& p : face) {
            p += 8;
        }
        two.faces.push_back(face);
    }
    REQUIRE(m.document.set_mesh(m.cube, scene::MeshRef(two), "Two").ok());
    m.editor.sync(m.document);
    m.editor.set_element(Element::Point);
    m.editor.select_box(m.mapping(), {100, 50}, {1300, 850}, false);
    CHECK(m.editor.points().size() == 7); // Those of the first cube.
    CHECK(*m.editor.points().rbegin() < 8);
    m.editor.see_through = true;
    m.editor.select_box(m.mapping(), {100, 50}, {1300, 850}, false);
    CHECK(m.editor.points().size() == 16);
}
