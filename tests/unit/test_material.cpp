// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/material/material_file.hpp"
#include "nexforge/material/program.hpp"
#include "nexforge/material/templates.hpp"

#include <doctest/doctest.h>
#include <ostream>

#include <random>
#include <set>

using namespace nf;
using namespace nf::material;

namespace {

NodeId add(Graph& graph, std::string_view type) { return graph.add(*find_type(type), {}); }

std::size_t input(std::string_view type, std::string_view key) {
    return *find_pin(find_type(type)->inputs, key);
}

} // namespace

TEST_CASE("Every kind of node has its own key, a name and pins that exist") {
    std::set<std::string_view> keys;
    for (const NodeType& type : node_types()) {
        CAPTURE(type.key);
        CHECK(keys.insert(type.key).second);
        CHECK_FALSE(type.name.empty());
        for (const auto* pins : {&type.inputs, &type.outputs}) {
            std::set<std::string_view> own;
            for (const Pin& pin : *pins) {
                CHECK(own.insert(pin.key).second);
                CHECK(pin.size >= texture_size);
                CHECK(pin.size <= 4);
            }
        }
        for (const Pin& pin : type.inputs) {
            // Without a number, something else has to be used.
            CHECK((pin.edit == Pin::Edit::None) != pin.code.empty());
        }
    }
}

TEST_CASE("Nodes are connected, and never in a circle") {
    Graph graph;
    const NodeId a = add(graph, "add");
    const NodeId b = add(graph, "multiply");
    const NodeId out = graph.output().id;
    REQUIRE(graph.connect({a, 0, b, 0}));
    REQUIRE(graph.connect({b, 0, out, 0}));
    CHECK(graph.depends_on(out, a));
    CHECK_FALSE(graph.depends_on(a, out));
    CHECK_FALSE(graph.connect({b, 0, a, 0}));
    CHECK_FALSE(graph.connect({a, 0, a, 1}));
    CHECK_FALSE(graph.connect({a, 5, b, 1}));
    CHECK_FALSE(graph.connect({a, 0, b, 7}));
    CHECK_FALSE(graph.connect({99, 0, b, 0}));
    CHECK(graph.links().size() == 2);

    // A second link to the same input replaces the first one.
    REQUIRE(graph.connect({a, 0, out, 0}));
    CHECK(graph.links().size() == 2);
    CHECK(graph.link_to(out, 0)->from == a);

    graph.disconnect(out, 0);
    CHECK(graph.link_to(out, 0) == nullptr);
    const std::array all{a, b, out};
    graph.remove(all);
    CHECK(graph.nodes().size() == 1); // The output stays.
    CHECK(graph.links().empty());
}

TEST_CASE("Copies keep the links between them") {
    Graph graph;
    const NodeId a = add(graph, "noise");
    const NodeId b = add(graph, "multiply");
    graph.find(a)->values[1].x = 42.0F;
    REQUIRE(graph.connect({a, 0, b, 0}));
    REQUIRE(graph.connect({b, 0, graph.output().id, 0}));
    const std::array both{a, b, graph.output().id};
    const auto made = graph.duplicate(graph, both, {10.0F, 20.0F});
    REQUIRE(made.size() == 2);
    CHECK(graph.nodes().size() == 5);
    CHECK(graph.find(made[0])->values[1].x == 42.0F);
    CHECK(graph.find(made[0])->place == Vec2{10.0F, 20.0F});
    REQUIRE(graph.link_to(made[1], 0) != nullptr);
    CHECK(graph.link_to(made[1], 0)->from == made[0]);
    CHECK(graph.link_to(graph.output().id, 0)->from == b);
}

TEST_CASE("Only what the output needs becomes code, each node once") {
    Graph graph;
    const NodeId noise = add(graph, "noise");
    const NodeId sum = add(graph, "add");
    (void)add(graph, "cells");
    REQUIRE(graph.connect({noise, 0, sum, 0}));
    REQUIRE(graph.connect({noise, 0, sum, 1}));
    REQUIRE(graph.connect({sum, 0, graph.output().id, input("output", "roughness")}));
    const Program program = make_program(graph);
    CHECK(program.problems.empty());
    CHECK(program.code.find("nf_cells") == std::string::npos);
    const auto call = program.code.find("= nf_fractal(");
    REQUIRE(call != std::string::npos);
    CHECK(program.code.find("= nf_fractal(", call + 1) == std::string::npos);
    CHECK_FALSE(program.moves);
    CHECK_FALSE(program.holes);
}

TEST_CASE("Other numbers do not change the code") {
    Graph graph;
    const NodeId colour = add(graph, "colour");
    REQUIRE(graph.connect({colour, 0, graph.output().id, 0}));
    const Program before = make_program(graph);
    graph.find(colour)->values[0] = {0.1F, 0.2F, 0.3F, 0.0F};
    graph.find(colour)->place = {500.0F, 1.0F};
    const Program after = make_program(graph);
    CHECK(before.code == after.code);
    CHECK(before.values != after.values);
    CHECK(before.values.size() == after.values.size());
}

TEST_CASE("Numbers that do not fit together are a problem of their node") {
    Graph graph;
    const NodeId two = add(graph, "vector2");
    const NodeId three = add(graph, "vector3");
    const NodeId sum = add(graph, "add");
    REQUIRE(graph.connect({two, 0, sum, 0}));
    REQUIRE(graph.connect({three, 0, sum, 1}));
    REQUIRE(graph.connect({sum, 0, graph.output().id, 0}));
    const Program program = make_program(graph);
    REQUIRE(program.problems.size() == 1);
    CHECK(program.problems[0].node == sum);
    CHECK(program.problems[0].text.find("do not fit") != std::string::npos);
    // One number fits everything.
    const NodeId one = add(graph, "number");
    REQUIRE(graph.connect({one, 0, sum, 0}));
    CHECK(make_program(graph).problems.empty());
}

TEST_CASE("Pictures are shared, counted, and missing ones are a problem") {
    Graph graph;
    const NodeId sum = add(graph, "add");
    REQUIRE(graph.connect({sum, 0, graph.output().id, 0}));
    const AssetId id = AssetId::generate();
    const NodeId a = add(graph, "picture");
    const NodeId b = add(graph, "picture");
    graph.find(a)->picture = id;
    REQUIRE(graph.connect({a, 0, sum, 0}));
    REQUIRE(graph.connect({b, 0, sum, 1}));
    Program program = make_program(graph);
    REQUIRE(program.problems.size() == 1);
    CHECK(program.problems[0].node == b);
    CHECK(program.pictures.size() == 1);
    graph.find(b)->picture = id;
    program = make_program(graph);
    CHECK(program.problems.empty());
    CHECK(program.pictures.size() == 1);
    // The same file with another meaning is another texture.
    graph.find(b)->use = PictureUse::Normals;
    CHECK(make_program(graph).pictures.size() == 2);

    // One too many.
    NodeId last = sum;
    for (std::size_t i = 0; i < max_pictures; ++i) {
        const NodeId picture = add(graph, "picture");
        graph.find(picture)->picture = AssetId::generate();
        const NodeId next = add(graph, "add");
        REQUIRE(graph.connect({last, 0, next, 0}));
        REQUIRE(graph.connect({picture, 0, next, 1}));
        last = next;
    }
    REQUIRE(graph.connect({last, 0, graph.output().id, 0}));
    program = make_program(graph);
    CHECK(program.pictures.size() == max_pictures);
    CHECK(program.problems.size() == 2);
}

TEST_CASE("Masked makes holes, and time makes it move") {
    Graph graph;
    CHECK_FALSE(make_program(graph).holes);
    graph.settings.blend = Blend::Masked;
    CHECK(make_program(graph).holes);
    const NodeId time = add(graph, "time");
    CHECK_FALSE(make_program(graph).moves);
    REQUIRE(graph.connect({time, 0, graph.output().id, 0}));
    CHECK(make_program(graph).moves);
}

TEST_CASE("A material file holds everything, and always the same text") {
    for (const Template& one : templates()) {
        CAPTURE(one.name);
        Graph graph = one.make();
        graph.settings.double_sided = true;
        graph.settings.dither_mask = true;
        graph.settings.mask_clip = 0.7F;
        graph.settings.refraction = Refraction::Offset;
        graph.settings.casts_shadow = false;
        graph.settings.fully_rough = true;
        graph.settings.tangent_normals = false;
        graph.settings.depth_test = false;
        graph.settings.fog = false;
        graph.settings.wireframe = true;
        const NodeId picture = add(graph, "picture");
        graph.find(picture)->picture = AssetId::generate();
        graph.find(picture)->use = PictureUse::NormalsDirectX;
        graph.find(picture)->wrap = Wrap::Mirror;
        graph.find(picture)->mip = MipMode::Bias;
        graph.find(picture)->collapsed = true;
        const NodeId note = add(graph, "comment");
        graph.find(note)->text = "Umlaute äöü, \"quotes\" and\nlines";
        const std::string text = write_material(graph);
        const auto read = read_material(text);
        if (!read) {
            FAIL(read.error().message);
        }
        CHECK(write_material(read.value()) == text);
        CHECK((read.value().nodes() == graph.nodes()));
        CHECK(read.value().links().size() == graph.links().size());
        CHECK(read.value().settings == graph.settings);
        const Program before = make_program(graph);
        const Program after = make_program(read.value());
        CHECK(before.code == after.code);
        CHECK(before.values == after.values);
        CHECK(make_program(one.make()).problems.empty());
    }
}

TEST_CASE("Damaged material files give an error that says where") {
    const auto message = [](std::string_view nodes) {
        const auto read = read_material(R"({"format":"nexforge-material","version":1,"nodes":[)" +
                                        std::string(nodes) + "]}");
        return read ? std::string("accepted") : read.error().message;
    };
    const std::string output = R"({"id":1,"type":"output"})";
    CHECK(message(output) == "accepted");
    const auto has = [](const std::string& text, std::string_view part) {
        CAPTURE(text);
        CHECK(text.find(part) != std::string::npos);
    };
    has(message(""), "nodes");
    has(message(R"({"id":1,"type":"add"})"), "output");
    has(message(output + "," + output), "nodes[1]");
    has(message(output + R"(,{"id":1,"type":"add"})"), "number 1");
    has(message(output + R"(,{"id":2,"type":"magic"})"), "nodes[1].type");
    has(message(output + R"(,{"id":2,"type":"add","inputs":{"q":1}})"), "inputs.q");
    has(message(output + R"(,{"id":2,"type":"add","inputs":{"a":"x"}})"), "inputs.a");
    has(message(output + R"(,{"id":2,"type":"add","inputs":{"a":{"node":9,"output":"out"}}})"),
        "does not exist");
    has(message(output + R"(,{"id":2,"type":"add","inputs":{"a":{"node":2,"output":"out"}}})"),
        "circle");
    has(message(output + R"(,{"id":2,"type":"picture","use":"magic"})"), ".use");
    has(message(output + R"(,{"id":2,"type":"add","surprise":1})"), "surprise");
    has(message(R"({"id":1,"type":"output","inputs":{"normal":[0,0,1]}})"), "only be connected");
    CHECK_FALSE(read_material("{}"));
    CHECK_FALSE(read_material(""));
    CHECK_FALSE(read_material(R"({"format":"nexforge-material","version":3,"nodes":[]})"));
}

TEST_CASE("Random damage never gives a graph that breaks the rules") {
    std::mt19937 random(7);
    const std::string good = write_material(templates()[1].make());
    int accepted = 0;
    for (int i = 0; i < 4000; ++i) {
        std::string text = good;
        for (int k = 0; k < 1 + i % 3; ++k) {
            text[random() % text.size()] = static_cast<char>(32 + random() % 95);
        }
        const auto read = read_material(text);
        if (read) {
            ++accepted;
            const Program program = make_program(read.value());
            CHECK_FALSE(program.code.empty());
            CHECK(program.values.size() <= max_values);
        }
    }
    CHECK(accepted > 0);
}

TEST_CASE("The material file of every version can still be read") {
    for (int version = 1; version <= material_format_version; ++version) {
        const auto read = load_material(std::filesystem::path(NEXFORGE_SOURCE_DIR) / "tests/data" /
                                        ("version_" + std::to_string(version) + ".nfmaterial"));
        if (!read) {
            FAIL(read.error().message);
        }
        CHECK(make_program(read.value()).pictures.size() == 1);
    }
}

TEST_CASE("Older materials keep their holes") {
    const auto read = [](std::string_view inputs) {
        return read_material(
                   R"({"format":"nexforge-material","version":1,"nodes":[{"id":1,"type":"output")" +
                   std::string(inputs) + "}]}")
            .value();
    };
    CHECK(read("").settings.blend == Blend::Opaque);
    const Graph holes = read(R"(,"inputs":{"opacity":0.4})");
    CHECK(holes.settings.blend == Blend::Masked);
    CHECK(holes.settings.mask_clip == 0.5F);
    CHECK(holes.output().values[input("output", "opacity_mask")].x == 0.4F);
    CHECK(holes.output().values[input("output", "opacity")].x == 1.0F);
}

TEST_CASE("The settings say which inputs count, and the others make no code") {
    const auto used = [](Settings settings, std::string_view key) {
        return output_pin(settings, key).used;
    };
    for (const Pin& pin : output_type().inputs) { // Each has a use somewhere.
        CAPTURE(pin.key);
        bool anywhere = false;
        for (int blend = 0; blend < 6; ++blend) {
            for (int shading = 0; shading < 8; ++shading) {
                anywhere |= used({.blend = static_cast<Blend>(blend),
                                  .shading = static_cast<Shading>(shading),
                                  .refraction = Refraction::Index},
                                 pin.key);
            }
        }
        CHECK(anywhere);
    }
    CHECK_FALSE(used({}, "opacity"));
    CHECK_FALSE(used({}, "opacity_mask"));
    CHECK_FALSE(used({}, "subsurface"));
    CHECK(used({.blend = Blend::Masked}, "opacity_mask"));
    CHECK(used({.blend = Blend::Translucent}, "opacity"));
    CHECK_FALSE(used({.shading = Shading::Unlit}, "colour"));
    CHECK(used({.shading = Shading::Unlit}, "glow"));
    CHECK_FALSE(used({.fully_rough = true}, "roughness"));
    CHECK(output_pin({.shading = Shading::ClearCoat}, "custom").name == "Clear coat");
    CHECK(output_pin({.shading = Shading::Cloth}, "subsurface").name == "Fuzz colour");

    Graph graph;
    const std::string before = make_program(graph).code;
    const NodeId noise = add(graph, "noise");
    const std::size_t opacity = input("output", "opacity");
    REQUIRE(graph.connect({noise, 0, graph.output().id, opacity}));
    CHECK_FALSE(input_used(graph, graph.output(), opacity));
    CHECK(make_program(graph).code == before);
    graph.settings.blend = Blend::Translucent;
    CHECK(input_used(graph, graph.output(), opacity));
    CHECK(make_program(graph).code.find("nf_fractal") != std::string::npos);
}

TEST_CASE("A whole picture goes into several nodes, and only where one is wanted") {
    Graph graph;
    const NodeId object = add(graph, "texture_object");
    const NodeId a = add(graph, "picture");
    const NodeId b = add(graph, "aligned");
    const NodeId sum = add(graph, "add");
    const AssetId id = AssetId::generate();
    graph.find(object)->picture = id;
    CHECK_FALSE(graph.connect({object, 0, sum, 0}));
    CHECK_FALSE(graph.connect({sum, 0, a, input("picture", "texture")}));
    REQUIRE(graph.connect({object, 0, a, input("picture", "texture")}));
    REQUIRE(graph.connect({object, 0, b, input("aligned", "texture")}));
    REQUIRE(graph.connect({a, 0, sum, 0}));
    REQUIRE(graph.connect({b, 0, sum, 1}));
    REQUIRE(graph.connect({sum, 0, graph.output().id, 0}));
    Program program = make_program(graph);
    CHECK(program.problems.empty());
    REQUIRE(program.pictures.size() == 1);
    CHECK(program.pictures[0].id == id);
    // Other edges need another sampler.
    graph.disconnect(a, input("picture", "texture"));
    graph.find(a)->picture = id;
    graph.find(a)->wrap = Wrap::Clamp;
    program = make_program(graph);
    CHECK(program.pictures.size() == 2);
}
