// SPDX-License-Identifier: Apache-2.0
//
// Materials made of nodes, from the file to the picture.
#include "gpu_test.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/material/material_file.hpp"
#include "nexforge/material/templates.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <chrono>
#include <cstdlib>
#include <map>
#include <ostream>

using namespace nf;
using namespace nf::material;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

/// A ball with a material, and files that are found by their ID.
struct Stage {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    std::unique_ptr<SceneRenderer> scenes = SceneRenderer::create(*renderer).value();
    scene::Scene scene;
    scene::Entity ball = scene.create("Ball");
    std::map<AssetId, std::filesystem::path> files;
    std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "nexforge_test_material_cache";

    Stage() {
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
        scenes->materials().set_finder([this](AssetId id) -> std::optional<std::filesystem::path> {
            const auto found = files.find(id);
            return found == files.end() ? std::nullopt : std::optional(found->second);
        });
    }
    ~Stage() { std::filesystem::remove_all(folder); }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    void show(std::optional<AssetId> id, scene::Shape shape = scene::Shape::Sphere) {
        scene::Components components;
        components.shape = scene::ShapeComponent{shape, {0.9F, 0.05F, 0.05F}};
        components.shape->material = id;
        REQUIRE(scene.set_components(ball, components));
    }
    Image capture(std::uint32_t size = 64, double time = 0.0) {
        const auto picture = scenes->collect(scene, 0.0F, time);
        const Mat4 camera = scene::OrbitCamera({}, 1.5F, 0.4F, 0.3F).view_projection(1.0F);
        ray::FrameInput input{{size, size}, {0.02F, 0.02F, 0.03F, 1.0F}, camera, picture.draws};
        input.time = picture.time;
        ray::Lighting lighting;
        const std::array<ray::Light, 2> lights{
            {{ray::Light::Type::Directional, {}, normalise(Vec3{-0.5F, -0.7F, -0.6F}), {2, 2, 2}},
             {ray::Light::Type::Point, {1.5F, 1.0F, 2.0F}, {}, {1, 1, 1}}}};
        lighting.lights = lights;
        input.lighting = lighting;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
    AssetId save(const Graph& graph, const std::string& name) {
        const AssetId id = AssetId::generate();
        files[id] = folder / name;
        REQUIRE(save_material(graph, files[id]));
        return id;
    }
};

std::size_t output_input(std::string_view key) { return *find_pin(output_type().inputs, key); }

/// So that a file counts as changed, however fast this computer is.
std::filesystem::file_time_type later(int seconds) {
    static const auto start = std::filesystem::file_time_type::clock::now();
    return start + std::chrono::seconds(seconds);
}

bool same(const Image& a, const Image& b) { return a.pixels == b.pixels; }

} // namespace

TEST_CASE("Every output of every kind of node can be drawn") {
    Stage stage;
    const AssetId id = AssetId::generate();
    stage.show(id);
    // Alone, and with something of each length where it takes any. All in one graph, since
    // compiling takes time. A problem names the node.
    for (const char* source : {"", "number", "vector2", "vector3", "picture"}) {
        CAPTURE(source);
        Graph graph;
        NodeId sum = graph.add(*find_type("number"), {});
        for (const NodeType& type : node_types()) {
            if (&type == &output_type()) {
                continue;
            }
            const NodeId node = graph.add(type, {});
            for (std::size_t i = 0; i < type.inputs.size() && *source != '\0'; ++i) {
                if (type.inputs[i].size == texture_size) {
                    REQUIRE(graph.connect({graph.add(texture_object_type(), {}), 0, node, i}));
                } else if (type.inputs[i].linkable) {
                    REQUIRE(graph.connect({graph.add(*find_type(source), {}), 0, node, i}));
                }
            }
            for (std::size_t output = 0; output < type.outputs.size(); ++output) {
                if (type.outputs[output].size == texture_size) {
                    continue; // Is used for the inputs above.
                }
                const NodeId split = graph.add(*find_type("split"), {});
                const NodeId next = graph.add(*find_type("add"), {});
                REQUIRE(graph.connect({node, output, split, 0}));
                REQUIRE(graph.connect({split, 0, next, 0}));
                REQUIRE(graph.connect({sum, 0, next, 1}));
                sum = next;
            }
        }
        REQUIRE(graph.connect({sum, 0, graph.output().id, 0}));
        stage.scenes->materials().edit(id, graph);
        CHECK(stage.scenes->materials().problem(id) == "");
        REQUIRE(stage.scenes->materials().get(id) != nullptr);
        for (const Program::Problem& problem : stage.scenes->materials().get(id)->problems) {
            CHECK(problem.text == "Choose a picture");
        }
        (void)stage.capture(8);
    }
    CHECK(stage.scenes->materials().shader_count() == 1);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Templates look like something, and like nothing else") {
    Stage stage;
    std::vector<Image> images;
    for (const Template& one : templates()) {
        CAPTURE(one.name);
        stage.show(stage.save(one.make(), std::string(one.name) + ".nfmaterial"));
        images.push_back(stage.capture(160));
        if (const char* folder = std::getenv("NEXFORGE_TEST_PICTURES")) {
            CHECK(write_png(std::filesystem::path(folder) / (std::string(one.name) + ".png"),
                            images.back()));
        }
        for (std::size_t i = 0; i + 1 < images.size(); ++i) {
            CHECK_FALSE(same(images[i], images.back()));
        }
    }
    // Lava flows, marble does not.
    const Image before = stage.capture(64, 0.0);
    CHECK_FALSE(same(before, stage.capture(64, 2.0)));
    CHECK(stage.scenes->collect(stage.scene).moves);
    stage.show(stage.save(templates()[5].make(), "again.nfmaterial"));
    CHECK(same(stage.capture(64, 0.0), stage.capture(64, 2.0)));
    CHECK_FALSE(stage.scenes->collect(stage.scene).moves);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("A saved material looks the same after loading") {
    Stage stage;
    const Graph graph = templates()[1].make();
    const AssetId edited = AssetId::generate();
    stage.scenes->materials().edit(edited, graph);
    stage.show(edited);
    const Image before = stage.capture();
    stage.show(stage.save(graph, "bricks.nfmaterial"));
    CHECK(same(before, stage.capture()));
    // Both have the same shader.
    CHECK(stage.scenes->materials().shader_count() == 1);
}

TEST_CASE("Changed files of materials and pictures are noticed, and lost ones do no harm") {
    Stage stage;
    Graph graph;
    const NodeId picture = graph.add(picture_type(), {});
    const AssetId texture = AssetId::generate();
    const auto paint = [&](std::array<std::uint8_t, 4> c, int second) {
        stage.files[texture] = stage.folder / "picture.png";
        REQUIRE(write_png(stage.files[texture], {1, 1, {c[0], c[1], c[2], c[3]}}));
        std::filesystem::last_write_time(stage.files[texture], later(10 * second));
    };
    paint({255, 0, 0, 255}, 0);
    graph.find(picture)->picture = texture;
    REQUIRE(graph.connect({picture, 0, graph.output().id, 0}));
    const AssetId id = stage.save(graph, "own.nfmaterial");
    stage.show(id);
    const auto middle = [&] {
        const Image image = stage.capture();
        return image.at(32, 32);
    };
    CHECK(middle()[0] > 2 * middle()[1]);

    paint({0, 255, 0, 255}, 1);
    stage.scenes->materials().refresh();
    CHECK(middle()[1] > 2 * middle()[0]);

    // The file changes, but not while somebody works on it here.
    Graph blue;
    blue.find(blue.output().id)->values[0] = {0.0F, 0.0F, 1.0F, 0.0F};
    stage.scenes->materials().edit(id, graph);
    REQUIRE(save_material(blue, stage.files[id]));
    std::filesystem::last_write_time(stage.files[id], later(100));
    stage.scenes->materials().refresh();
    CHECK(middle()[1] > 2 * middle()[0]);
    stage.scenes->materials().settle(id);
    std::filesystem::last_write_time(stage.files[id], later(110));
    stage.scenes->materials().refresh();
    CHECK(middle()[2] > 2 * middle()[0]);

    // A missing picture is a problem of its node, and the rest still works.
    stage.files.erase(texture);
    stage.scenes->materials().edit(id, graph);
    const MaterialCache::Material* material = stage.scenes->materials().get(id);
    REQUIRE(material != nullptr);
    REQUIRE(material->problems.size() == 1);
    CHECK(material->problems[0].node == picture);
    (void)stage.capture();

    // Without the material, the shape has its own colour.
    stage.scenes->materials().settle(id);
    stage.files.erase(id);
    stage.scenes->materials().refresh();
    CHECK(stage.scenes->materials().get(id) == nullptr);
    CHECK_FALSE(stage.scenes->materials().problem(id).empty());
    CHECK(middle()[0] > 2 * middle()[1]);
    CHECK(stage.scenes->materials().shader_count() == 0);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("An opacity mask leaves holes, and both sides can be seen") {
    Stage stage;
    Graph graph;
    graph.settings.blend = Blend::Masked;
    const NodeId checker = graph.add(*find_type("checker"), {});
    REQUIRE(graph.connect({checker, 0, graph.output().id, output_input("opacity_mask")}));
    const AssetId id = AssetId::generate();
    stage.show(id);
    const auto covered = [&] {
        const Image image = stage.capture();
        int count = 0;
        for (std::uint32_t y = 0; y < 64; ++y) {
            for (std::uint32_t x = 0; x < 64; ++x) {
                count += image.at(x, y)[0] > 60 ? 1 : 0;
            }
        }
        return count;
    };
    stage.scenes->materials().edit(id, Graph());
    const int whole = covered();
    stage.scenes->materials().edit(id, graph);
    const int front = covered();
    graph.settings.double_sided = true;
    stage.scenes->materials().edit(id, graph);
    CHECK(front < whole * 7 / 10);
    CHECK(front > whole * 3 / 10);
    CHECK(covered() > front);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("World coordinates do not stretch with the object") {
    Stage stage;
    Graph graph;
    const NodeId place = graph.add(*find_type("world_coordinates"), {});
    const NodeId checker = graph.add(*find_type("checker"), {});
    graph.find(checker)->values[1].x = 1.0F;
    REQUIRE(graph.connect({place, 0, checker, 0}));
    REQUIRE(graph.connect({checker, 0, graph.output().id, 0}));
    const AssetId id = AssetId::generate();
    stage.scenes->materials().edit(id, graph);
    stage.show(id, scene::Shape::Plane);
    const auto changes = [&](float size) { // Along a line on a floor of this size.
        scene::Transform transform;
        transform.scale = {size, 1.0F, size};
        REQUIRE(stage.scene.set_local(stage.ball, transform));
        const auto picture = stage.scenes->collect(stage.scene);
        const Mat4 camera = scene::OrbitCamera({0.0F, 0.0F, 0.5F}, 8.0F, 0.0F, radians(89.9F))
                                .view_projection(1.0F);
        const ray::FrameInput input{{200, 200}, {}, camera, picture.draws};
        const Image image = *stage.renderer->render_and_capture(input).value();
        int count = 0;
        for (std::uint32_t x = 1; x < 200; ++x) {
            count += std::abs(image.at(x, 100)[0] - image.at(x - 1, 100)[0]) > 40 ? 1 : 0;
        }
        return count;
    };
    const int large = changes(40.0F);
    CHECK(large >= 4);
    CHECK(changes(80.0F) == large);
}
