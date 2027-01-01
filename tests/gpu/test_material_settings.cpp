// SPDX-License-Identifier: Apache-2.0
//
// What the settings of a material do: blend modes, shading models, refraction and so on.
#include "gpu_test.hpp"

#include "nexforge/geometry/primitives.hpp"
#include "nexforge/material/program.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ostream>

using namespace nf;
using namespace nf::material;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

Vec3 colour_at(const Image& image, std::uint32_t x, std::uint32_t y) {
    const auto pixel = image.at(x, y);
    return linear_from_srgb({static_cast<float>(pixel[0]) / 255.0F,
                             static_cast<float>(pixel[1]) / 255.0F,
                             static_cast<float>(pixel[2]) / 255.0F});
}
bool near(Vec3 a, Vec3 b) { return length(a - b) < 0.02F; }
bool same(const Image& a, const Image& b) { return a.pixels == b.pixels; }

/// Squares above each other, seen from straight above, without light.
struct Stack {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    ray::MeshHandle square = renderer->create_mesh(geometry::make_plane(4.0F, 4.0F)).value();
    Mat4 camera = scene::OrbitCamera({}, 2.2F, 0.0F, radians(89.9F)).view_projection(1.0F);
    std::vector<ray::DrawItem> items;

    void add(float height, std::string_view code, ray::ShaderOptions options = {}) {
        const auto shader = renderer->create_shader(code, options);
        if (!shader) {
            FAIL(shader.error().describe());
        }
        ray::DrawItem item;
        item.mesh = square;
        item.lit = false;
        item.transform = translation({0.0F, height, 0.0F});
        item.material = renderer->create_material({shader.value(), {}, {}}).value();
        item.surface.alpha_cutoff = options.holes ? 0.5F : 0.0F;
        items.push_back(item);
    }
    Image capture() {
        auto image = renderer->render_and_capture({{64, 64}, {}, camera, items});
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
    Vec3 middle() { return colour_at(capture(), 32, 32); }
};

constexpr const char* ground =
    "void material(inout Surface surface) { surface.colour = vec3(0.4, 0.6, 0.2); }";

std::string layer(int blend, std::string_view colour, std::string_view opacity,
                  std::string_view more = "") {
    return "#define BLEND_MODE " + std::to_string(blend) + "\n" + std::string(more) +
           "\nvoid material(inout Surface surface) { surface.colour = vec3(" + std::string(colour) +
           "); surface.opacity = " + std::string(opacity) + "; }";
}

/// A ball with a material that was made from nodes, in front of a wall, in daylight.
struct Stage {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    std::unique_ptr<SceneRenderer> scenes = SceneRenderer::create(*renderer).value();
    scene::Scene scene;
    scene::Entity ball = scene.create("Ball");
    AssetId id = AssetId::generate();
    std::uint32_t size = 64;
    bool shadows = false;
    Vec3 sunlight{2.0F, 2.0F, 2.0F};

    Stage() {
        scene::Components components;
        components.shape = scene::ShapeComponent{scene::Shape::Sphere, {0.9F, 0.05F, 0.05F}};
        components.shape->material = id;
        REQUIRE(scene.set_components(ball, components));
        scene::Components floor;
        floor.shape = scene::ShapeComponent{scene::Shape::Cube, {0.1F, 0.3F, 0.8F}};
        const scene::Entity below = scene.create("Floor");
        REQUIRE(scene.set_components(below, floor));
        scene::Transform flat;
        flat.position = {0.0F, -1.0F, 0.0F};
        flat.scale = {5.0F, 0.2F, 5.0F};
        REQUIRE(scene.set_local(below, flat));
    }
    void place(Vec3 position) {
        scene::Transform transform;
        transform.position = position;
        REQUIRE(scene.set_local(ball, transform));
    }
    void use(const Graph& graph) {
        scenes->materials().edit(id, graph);
        REQUIRE(scenes->materials().problem(id) == "");
        const MaterialCache::Material* material = scenes->materials().get(id);
        REQUIRE(material != nullptr);
        REQUIRE(material->problems.empty());
    }
    Image capture() {
        const auto picture = scenes->collect(scene, 0.0F, 0.0);
        const scene::OrbitCamera orbit({}, 2.6F, 0.4F, 0.5F);
        ray::FrameInput input{
            {size, size}, {0.02F, 0.02F, 0.03F, 1.0F}, orbit.view_projection(1.0F), picture.draws};
        ray::Lighting lighting;
        const std::array<ray::Light, 1> lights{{{ray::Light::Type::Directional,
                                                 {},
                                                 normalise(Vec3{-0.5F, -0.9F, -0.3F}),
                                                 sunlight,
                                                 shadows}}};
        lighting.lights = lights;
        input.lighting = lighting;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
};

std::size_t pin(std::string_view key) { return *find_pin(output_type().inputs, key); }
void set(Graph& graph, std::string_view key, Vec4 value) {
    graph.find(graph.output().id)->values[pin(key)] = value;
}
Vec4 all(float value) { return {value, value, value, value}; }

float brightness(const Image& image) {
    float sum = 0.0F;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const Vec3 c = colour_at(image, x, y);
            sum += c.x + c.y + c.z;
        }
    }
    return sum / static_cast<float>(image.width * image.height);
}

} // namespace

TEST_CASE("Blend modes follow their formulas") {
    const Vec3 back{0.4F, 0.6F, 0.2F};
    const Vec3 front{0.8F, 0.1F, 0.4F};
    const auto blended = [&](int mode, ray::Blend blend) {
        Stack stack;
        stack.add(0.0F, ground);
        stack.add(0.2F, layer(mode, "0.8, 0.1, 0.4", "0.25"), {.blend = blend});
        const Vec3 seen = stack.middle();
        check_no_validation_messages(*stack.renderer);
        return seen;
    };
    CHECK(near(blended(0, ray::Blend::Opaque), front));
    CHECK(near(blended(2, ray::Blend::Layer), front * 0.25F + back * 0.75F));
    CHECK(near(blended(3, ray::Blend::Layer), front * 0.25F + back));
    CHECK(near(blended(4, ray::Blend::Multiply),
               {back.x * (0.75F + 0.25F * front.x), back.y * (0.75F + 0.25F * front.y),
                back.z * (0.75F + 0.25F * front.z)}));
    // There is nothing brighter than 1.
    CHECK(near(blended(5, ray::Blend::Layer),
               {1.0F, front.y + back.y * 0.75F, front.z + back.z * 0.75F}));
}

TEST_CASE("Transparent things are drawn from back to front, and behind solid ones not at all") {
    const ray::ShaderOptions options{.blend = ray::Blend::Layer};
    const std::string red = layer(2, "1.0, 0.0, 0.0", "0.5");
    const std::string blue = layer(2, "0.0, 0.0, 1.0", "0.5");
    const Vec3 wanted = Vec3{0.0F, 0.0F, 0.5F} + Vec3{0.25F, 0.0F, 0.0F} +
                        Vec3{0.4F, 0.6F, 0.2F} * 0.25F; // Blue is nearer.
    Stack stack;
    stack.add(0.4F, blue, options);
    stack.add(0.2F, red, options);
    stack.add(0.0F, ground);
    CHECK(near(stack.middle(), wanted));
    std::ranges::reverse(stack.items);
    CHECK(near(stack.middle(), wanted));

    stack.add(0.6F, "void material(inout Surface surface) { surface.colour = vec3(0.3); }");
    CHECK(near(stack.middle(), {0.3F, 0.3F, 0.3F}));
    // Unless it is always on top.
    stack.add(0.2F, layer(3, "0.0, 0.5, 0.0", "1.0"),
              {.blend = ray::Blend::Layer, .depth_test = false});
    CHECK(near(stack.middle(), {0.3F, 0.8F, 0.3F}));
    check_no_validation_messages(*stack.renderer);
}

TEST_CASE("Glass shows what is behind it, also moved and blurred") {
    const char* halves = "void material(inout Surface surface) {\n"
                         "    surface.colour = surface_position().x < 0.0 ? vec3(0.8, 0.0, 0.0)\n"
                         "                                                : vec3(0.0, 0.8, 0.0);\n"
                         "}";
    const auto glass = [](int kind, std::string_view rest) {
        return "#define BLEND_MODE 2\n#define BEHIND " + std::to_string(kind) +
               "\nvoid material(inout Surface surface) { surface.colour = vec3(0.0, 0.0, 1.0); " +
               std::string(rest) + " }";
    };
    const ray::ShaderOptions options{.behind = true};
    Stack plain;
    plain.add(0.0F, halves);
    const Image before = plain.capture();
    const auto through = [&](int kind, std::string_view rest) {
        Stack stack;
        stack.add(0.0F, halves);
        stack.add(0.2F, glass(kind, rest), options);
        Image image = stack.capture();
        check_no_validation_messages(*stack.renderer);
        return image;
    };
    const Image clear = through(1, "surface.opacity = 0.0;");
    for (const std::uint32_t x : {4U, 20U, 44U, 60U}) {
        CHECK(near(colour_at(clear, x, 30), colour_at(before, x, 30)));
    }
    const Image tinted = through(1, "surface.opacity = 0.25;");
    CHECK(near(colour_at(tinted, 10, 30), {0.6F, 0.0F, 0.25F}));
    // A quarter of the picture to the right, so the line is a quarter farther left.
    const Image moved = through(
        4, "surface.opacity = 0.0; surface.roughness = 0.0; surface.refraction = vec2(0.25, 0.0);");
    CHECK(near(colour_at(moved, 10, 30), {0.8F, 0.0F, 0.0F}));
    CHECK(near(colour_at(moved, 24, 30), {0.0F, 0.8F, 0.0F}));
    CHECK(near(colour_at(before, 24, 30), {0.8F, 0.0F, 0.0F}));
    const Image blurred =
        through(4, "surface.opacity = 0.0; surface.roughness = 1.0; surface.refraction = vec2(0);");
    const Vec3 middle = colour_at(blurred, 27, 30);
    CHECK(middle.x > 0.1F);
    CHECK(middle.y > 0.1F);
    // Flat glass does not bend anything if only its details count.
    const Image flat = through(3, "surface.opacity = 0.0; surface.roughness = 0.0; "
                                  "surface.refraction = vec2(1.5);");
    CHECK(near(colour_at(flat, 20, 30), colour_at(before, 20, 30)));
}

TEST_CASE("Every blend mode works with every shading model") {
    Stage stage;
    stage.size = 32;
    int number = 0;
    for (int blend = 0; blend < 6; ++blend) {
        for (int shading = 0; shading < 8; ++shading, ++number) {
            CAPTURE(blend);
            CAPTURE(shading);
            Graph graph;
            graph.settings = {.blend = static_cast<Blend>(blend),
                              .shading = static_cast<Shading>(shading),
                              .double_sided = number % 3 == 0,
                              .dither_mask = number % 2 == 0,
                              .refraction = static_cast<Refraction>(number % 4),
                              .fully_rough = number % 5 == 0,
                              .tangent_normals = number % 7 != 0,
                              .fog = number % 2 == 0,
                              .wireframe = number % 11 == 0};
            const NodeId noise = graph.add(*find_type("noise"), {});
            for (std::size_t i = 0; i < output_type().inputs.size(); ++i) {
                // Connected or a number, each in one half of the cases.
                if ((number + static_cast<int>(i)) % 2 == 0) {
                    REQUIRE(graph.connect({noise, 0, graph.output().id, i}));
                }
            }
            stage.use(graph);
            (void)stage.capture();
        }
    }
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Each shading model has a look of its own") {
    Stage stage;
    std::vector<Image> images;
    for (int shading = 0; shading < 7; ++shading) {
        Graph graph;
        graph.settings.shading = static_cast<Shading>(shading);
        set(graph, "subsurface", {0.9F, 0.4F, 0.2F, 0.0F});
        set(graph, "opacity", all(0.3F));
        set(graph, "glow", {0.1F, 0.2F, 0.0F, 0.0F});
        stage.use(graph);
        images.push_back(stage.capture());
        for (std::size_t i = 0; i + 1 < images.size(); ++i) {
            CAPTURE(i);
            CAPTURE(shading);
            CHECK_FALSE(same(images[i], images.back()));
        }
    }
    // Unlit is the same in any light.
    Graph unlit;
    unlit.settings.shading = Shading::Unlit;
    set(unlit, "glow", {0.1F, 0.4F, 0.0F, 0.0F});
    stage.use(unlit);
    const Vec3 day = colour_at(stage.capture(), 32, 32);
    stage.sunlight = {0.1F, 0.1F, 0.1F};
    CHECK(near(colour_at(stage.capture(), 32, 32), day));
    CHECK(day.y > day.x);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("The inputs of an ordinary surface change it, and where they start they do not") {
    Stage stage;
    stage.sunlight = {3.0F, 3.0F, 3.0F};
    Graph graph;
    set(graph, "roughness", all(0.3F));
    // On a pale surface, what is mirrored is missing from its colour.
    set(graph, "colour", {0.02F, 0.02F, 0.02F, 0.0F});
    stage.use(graph);
    const Image plain = stage.capture();
    const auto with = [&](std::string_view key, Vec4 value) {
        Graph other = graph;
        set(other, key, value);
        stage.use(other);
        return stage.capture();
    };
    CHECK(same(with("specular", all(0.5F)), plain));
    CHECK(brightness(with("specular", all(1.0F))) > brightness(plain));
    CHECK(brightness(with("specular", all(0.0F))) < brightness(plain));
    CHECK_FALSE(same(with("anisotropy", all(0.9F)), plain));
    CHECK(brightness(with("occlusion", all(0.0F))) < brightness(plain));
    // Opacity is for other settings.
    CHECK(same(with("opacity", all(0.2F)), plain));
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("World position offset moves the surface, and its shadow along with it") {
    Stage stage;
    stage.shadows = true;
    Graph graph;
    stage.use(graph);
    const Image before = stage.capture();
    stage.place({0.4F, 0.3F, 0.0F});
    const Image wanted = stage.capture();
    stage.place({});
    set(graph, "offset", {0.4F, 0.3F, 0.0F, 0.0F});
    stage.use(graph);
    const Image moved = stage.capture();
    CHECK_FALSE(same(before, moved));
    int different = 0;
    for (std::uint32_t y = 0; y < 64; ++y) {
        for (std::uint32_t x = 0; x < 64; ++x) {
            different += length(colour_at(moved, x, y) - colour_at(wanted, x, y)) > 0.03F ? 1 : 0;
        }
    }
    CHECK(different < 12); // Rounding at edges.
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("The mask makes holes below its limit, or fewer points") {
    const auto covered = [](float mask, float clip, bool dither) {
        Stage stage;
        Graph empty;
        empty.settings.blend = Blend::Masked;
        set(empty, "opacity_mask", all(0.0F));
        stage.use(empty);
        const Image nothing = stage.capture();
        Graph graph;
        graph.settings.blend = Blend::Masked;
        graph.settings.mask_clip = clip;
        graph.settings.dither_mask = dither;
        graph.settings.shading = Shading::Unlit;
        set(graph, "glow", {1.0F, 1.0F, 1.0F, 0.0F});
        set(graph, "opacity_mask", all(mask));
        stage.use(graph);
        const Image image = stage.capture();
        int count = 0;
        for (std::uint32_t y = 0; y < 64; ++y) {
            for (std::uint32_t x = 0; x < 64; ++x) {
                count += length(colour_at(image, x, y) - colour_at(nothing, x, y)) > 0.05F ? 1 : 0;
            }
        }
        return count;
    };
    const int whole = covered(0.5F, 0.3333F, false);
    CHECK(whole > 200);
    CHECK(covered(0.5F, 0.6F, false) == 0);
    const int part = covered(0.25F, 0.3333F, true);
    CHECK(part > whole / 8);
    CHECK(part < whole * 2 / 3);
}

TEST_CASE("Shadows are only thrown by solid materials that may") {
    Stage stage;
    stage.shadows = true;
    const auto floor = [&](Settings settings) {
        Graph graph;
        graph.settings = settings;
        set(graph, "opacity", all(0.0F));
        stage.use(graph);
        return brightness(stage.capture());
    };
    const float with = floor({});
    CHECK(floor({.casts_shadow = false}) > with * 1.01F);
    const float clear = floor({.blend = Blend::Translucent, .shading = Shading::Unlit});
    CHECK(clear ==
          doctest::Approx(floor(
              {.blend = Blend::Translucent, .shading = Shading::Unlit, .casts_shadow = false})));
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("A wireframe only shows edges") {
    Stage stage;
    stage.size = 512; // In a small picture the lines would cover everything.
    Graph graph;
    graph.settings.shading = Shading::Unlit;
    set(graph, "glow", {2.0F, 0.0F, 0.0F, 0.0F});
    stage.use(graph);
    const auto red = [&] {
        const Image image = stage.capture();
        float sum = 0.0F;
        for (std::uint32_t y = 0; y < image.height; ++y) {
            for (std::uint32_t x = 0; x < image.width; ++x) {
                sum += colour_at(image, x, y).x;
            }
        }
        return sum;
    };
    const float whole = red();
    graph.settings.wireframe = true;
    stage.use(graph);
    const float edges = red();
    CHECK(edges < whole);
    check_no_validation_messages(*stage.renderer);
}
