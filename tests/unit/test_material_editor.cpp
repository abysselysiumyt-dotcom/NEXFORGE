// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/material_editor.hpp"
#include "nexforge/material/templates.hpp"

#include <doctest/doctest.h>
#include <ostream>

using namespace nf;
using namespace nf::editor;
using material::find_type;
using material::NodeId;
using material::PictureUse;

TEST_CASE("Changes of a material are undone and redone in whole steps") {
    MaterialEditor editor{material::Graph()};
    const NodeId noise = editor.add(*find_type("noise"), {10.0F, 20.0F});
    CHECK(editor.selected(noise));
    for (int i = 0; i < 5; ++i) { // One gesture, as while dragging.
        editor.move_selected({1.0F, 0.0F});
    }
    CHECK(editor.graph().find(noise)->place == Vec2{15.0F, 20.0F});
    editor.end_gesture();
    editor.move_selected({0.0F, 7.0F});
    editor.undo();
    CHECK(editor.graph().find(noise)->place == Vec2{15.0F, 20.0F});
    editor.undo();
    CHECK(editor.graph().find(noise)->place == Vec2{10.0F, 20.0F});
    editor.undo();
    CHECK(editor.graph().find(noise) == nullptr);
    CHECK(editor.selection().empty());
    CHECK_FALSE(editor.can_undo());
    editor.redo();
    editor.redo();
    CHECK(editor.graph().find(noise)->place == Vec2{15.0F, 20.0F});

    // What changes nothing is no step.
    const auto revision = editor.revision();
    editor.change("Nothing", [](material::Graph&) {});
    CHECK(editor.revision() == revision);
    CHECK(editor.can_redo());
}

TEST_CASE("A line pulled into the empty space is connected to the new node") {
    MaterialEditor editor{material::Graph()};
    const NodeId out = editor.graph().output().id;
    const NodeId noise =
        editor.add(*find_type("noise"), {-300.0F, 50.0F}, MaterialEditor::OpenEnd{out, 2, true});
    REQUIRE(editor.graph().link_to(out, 2) != nullptr);
    CHECK(editor.graph().link_to(out, 2)->from == noise);
    // Its dot is where the line ended.
    CHECK(pin_place(editor.graph(), *editor.graph().find(noise), false, 0) == Vec2{-300.0F, 50.0F});
    const NodeId bump =
        editor.add(*find_type("bump"), {0.0F, 300.0F}, MaterialEditor::OpenEnd{noise, 0, false});
    CHECK(editor.graph().link_to(bump, 0)->from == noise);
    // Settings cannot be connected, so nothing happens there.
    const NodeId number =
        editor.add(*find_type("number"), {0.0F, 300.0F}, MaterialEditor::OpenEnd{noise, 0, false});
    CHECK(editor.graph().link_to(number, 0) == nullptr);
}

TEST_CASE("Pictures know what they are for from their name or from where they go") {
    CHECK(guess_use("Rock_Normal.png") == PictureUse::Normals);
    CHECK(guess_use("rock_nor_gl_2k.jpg") == PictureUse::Normals);
    CHECK(guess_use("rock_normal_dx.png") == PictureUse::NormalsDirectX);
    CHECK(guess_use("T_Wall_N.png") == PictureUse::Normals);
    CHECK(guess_use("wall_roughness.png") == PictureUse::Numbers);
    CHECK(guess_use("wall_ao.png") == PictureUse::Numbers);
    CHECK(guess_use("wall_diffuse.png") == PictureUse::Colour);
    CHECK(guess_use("portrait.png") == PictureUse::Colour);

    MaterialEditor editor{material::Graph()};
    const NodeId out = editor.graph().output().id;
    const NodeId picture = editor.add_picture(AssetId::generate(), "a.png", {});
    REQUIRE(editor.connect({picture, 0, out, 0}));
    CHECK(editor.graph().find(picture)->use == PictureUse::Colour);
    const NodeId other = editor.add_picture(AssetId::generate(), "b.png", {});
    REQUIRE(editor.connect(
        {other, 0, out, *material::find_pin(material::output_type().inputs, "normal")}));
    CHECK(editor.graph().find(other)->use == PictureUse::Normals);
    editor.undo(); // Together with the connection.
    CHECK(editor.graph().find(other)->use == PictureUse::Colour);
    CHECK(editor.graph().link_to(
              out, *material::find_pin(material::output_type().inputs, "normal")) == nullptr);
}

TEST_CASE("A comment goes around what is selected, and takes it along") {
    MaterialEditor editor{material::Graph()};
    const NodeId a = editor.add(*find_type("noise"), {0.0F, 4000.0F});
    const NodeId b = editor.add(*find_type("add"), {300.0F, 4000.0F});
    const NodeId outside = editor.add(*find_type("add"), {900.0F, 4000.0F});
    editor.select({a, b});
    const NodeId comment = editor.add_comment({});
    const NodeRect frame = rect_of(editor.graph(), *editor.graph().find(comment));
    CHECK(frame.contains(rect_of(editor.graph(), *editor.graph().find(a)).low));
    CHECK(frame.contains(rect_of(editor.graph(), *editor.graph().find(b)).high));
    editor.move_selected({10.0F, 0.0F});
    CHECK(editor.graph().find(a)->place.x == 10.0F);
    CHECK(editor.graph().find(b)->place.x == 310.0F);
    CHECK(editor.graph().find(outside)->place.x == 900.0F);

    CHECK(editor.nodes_in({{-50.0F, 3990.0F}, {5.0F, 4020.0F}}).empty());
    CHECK(editor.nodes_in({{-5.0F, 3990.0F}, {15.0F, 4020.0F}}) == std::set{a});
}

TEST_CASE("A collapsed node only shows what is connected") {
    MaterialEditor editor{material::Graph()};
    const NodeId noise = editor.add(*find_type("noise"), {});
    const NodeId sum = editor.add(*find_type("add"), {400.0F, 0.0F});
    REQUIRE(editor.connect({noise, 0, sum, 1}));
    const auto height = [&](NodeId id) {
        const NodeRect rect = rect_of(editor.graph(), *editor.graph().find(id));
        return rect.high.y - rect.low.y;
    };
    const float whole = height(noise);
    editor.change("Show pins", [&](material::Graph& graph) {
        graph.find(noise)->collapsed = true;
        graph.find(sum)->collapsed = true;
    });
    const material::Graph& graph = editor.graph();
    CHECK(height(noise) < whole);
    CHECK_FALSE(pin_visible(graph, *graph.find(sum), true, 0));
    CHECK(pin_visible(graph, *graph.find(sum), true, 1));
    // The connected one moves up to where the first one was.
    const float first = pin_place(graph, *graph.find(sum), true, 1).y;
    editor.change("Show pins", [&](material::Graph& g) { g.find(sum)->collapsed = false; });
    CHECK(pin_place(graph, *graph.find(sum), true, 0).y == first);

    const NodeId number = editor.add(*find_type("number"), {});
    CHECK(is_compact(*graph.find(number)));
    CHECK_FALSE(pin_visible(graph, *graph.find(number), true, 0));
    CHECK_FALSE(thumbnail_of(graph, *graph.find(number)));
    const NodeId picture = editor.add(material::picture_type(), {});
    const auto shown = thumbnail_of(graph, *graph.find(picture));
    REQUIRE(shown);
    CHECK(rect_of(graph, *graph.find(picture)).contains(shown->high));
}

TEST_CASE("Arranged nodes do not overlap, and lines go from left to right") {
    for (const material::Template& one : material::templates()) {
        CAPTURE(one.name);
        MaterialEditor editor{one.make()};
        const Vec2 before = editor.graph().output().place;
        editor.arrange();
        const auto& nodes = editor.graph().nodes();
        CHECK(editor.graph().output().place == before);
        for (std::size_t a = 0; a < nodes.size(); ++a) {
            for (std::size_t b = a + 1; b < nodes.size(); ++b) {
                CHECK_FALSE(
                    rect_of(editor.graph(), nodes[a]).touches(rect_of(editor.graph(), nodes[b])));
            }
        }
        for (const material::Link& link : editor.graph().links()) {
            CHECK(rect_of(editor.graph(), *editor.graph().find(link.from)).high.x <
                  rect_of(editor.graph(), *editor.graph().find(link.to)).low.x);
        }
        const auto revision = editor.revision();
        editor.arrange(); // Nothing is left to do.
        CHECK(editor.revision() == revision);
    }
}

TEST_CASE("Nodes are copied into another material, and the output never is") {
    MaterialEditor first{material::Graph()};
    const NodeId a = first.add(*find_type("noise"), {100.0F, 100.0F});
    const NodeId b =
        first.add(*find_type("bump"), {300.0F, 150.0F}, MaterialEditor::OpenEnd{a, 0, false});
    first.select({first.graph().output().id});
    CHECK_FALSE(first.can_copy());
    first.delete_selected();
    CHECK(first.graph().nodes().size() == 3);
    first.select_all();
    const material::Graph copied = first.copy();
    (void)b;

    MaterialEditor second{material::Graph()};
    second.paste(copied, {-500.0F, 0.0F});
    REQUIRE(second.selection().size() == 2);
    CHECK(second.graph().links().size() == 1);
    CHECK(second.graph().find(*second.selection().begin())->place == Vec2{-500.0F, 0.0F});
    second.undo();
    CHECK(second.graph().nodes().size() == 1);

    first.select({a});
    first.duplicate_selected();
    CHECK(first.graph().nodes().size() == 4);
    CHECK(first.selection().size() == 1);
    CHECK_FALSE(first.selected(a));
}
