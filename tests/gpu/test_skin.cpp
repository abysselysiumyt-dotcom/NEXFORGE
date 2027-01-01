// SPDX-License-Identifier: Apache-2.0
#include "gpu_test.hpp"

#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/geometry/skin.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/skin.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"
#include "nexforge/scene_renderer/skinned_model.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <ostream>

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

namespace {

/// How many pixels differ by more than rounding.
int differences(const Image& a, const Image& b) {
    REQUIRE(a.pixels.size() == b.pixels.size());
    int count = 0;
    for (std::size_t i = 0; i < a.pixels.size(); i += 4) {
        bool other = false;
        for (std::size_t c = 0; c < 3; ++c) {
            other |=
                std::abs(static_cast<int>(a.pixels[i + c]) - static_cast<int>(b.pixels[i + c])) > 3;
        }
        count += other ? 1 : 0;
    }
    return count;
}

/// A pole that two bones bend, above a floor, in the light of a lamp that throws shadows.
struct Stage {
    std::unique_ptr<ray::Renderer> renderer = make_renderer();
    std::unique_ptr<SceneRenderer> scenes = SceneRenderer::create(*renderer).value();
    scene::Scene scene;
    scene::Entity pole = scene.create("Pole");
    std::vector<scene::Entity> bones;

    explicit Stage(int rounding = 0) {
        geometry::PolyMesh mesh = geometry::poly_cylinder(12);
        for (Vec3& p : mesh.points) {
            p = {p.x * 0.3F, p.y * 1.6F, p.z * 0.3F};
        }
        // Several rings, since a mesh can only bend at its points.
        for (int cut = 0; cut < 2; ++cut) {
            geometry::FaceSet all;
            for (std::uint32_t f = 0; f < mesh.faces.size(); ++f) {
                all.insert(f);
            }
            mesh = geometry::subdivide_faces(mesh, all).value().mesh;
        }
        scene::Components components;
        components.shape = scene::ShapeComponent{scene::Shape::Custom, {0.9F, 0.4F, 0.1F}};
        components.shape->mesh = scene::MeshRef(mesh);
        components.shape->smooth = true;
        components.shape->rounding = rounding;
        const scene::Scene made = scene::make_skeleton(
            scene::Skeleton::Chain, geometry::surface_of(mesh), {1.0F, 1.0F, 1.0F}, 2);
        scene::Entity parent = pole;
        scene::SkinComponent& skin = components.skin.emplace();
        std::vector<geometry::BoneLine> lines;
        for (const scene::Entity bone : scene::bones_below(made, made.children({}).front())) {
            parent = scene.create(made.name(bone), parent);
            REQUIRE(scene.set_local(parent, made.local(bone)));
            REQUIRE(scene.set_components(parent, made.components(bone)));
            bones.push_back(parent);
            skin.bones.push_back({scene.id(parent), scene::matrix_between(scene, parent, pole)});
            lines.push_back(scene::bone_line(scene, pole, parent));
        }
        skin.weights =
            scene::WeightsRef(geometry::automatic_weights(geometry::surface_of(mesh), lines));
        REQUIRE(scene.set_components(pole, components));
        scene::Components floor;
        floor.shape = scene::ShapeComponent{scene::Shape::Plane, {0.6F, 0.6F, 0.6F}};
        const scene::Entity ground = scene.create("Floor");
        REQUIRE(scene.set_components(ground, floor));
        REQUIRE(scene.set_local(ground, {{0.0F, -0.8F, 0.0F}, {}, {6.0F, 1.0F, 6.0F}}));
        scene::Components light;
        light.light = scene::LightComponent{};
        light.light->strength = 2.0F;
        const scene::Entity sun = scene.create("Sun");
        REQUIRE(scene.set_components(sun, light));
        REQUIRE(scene.set_local(
            sun,
            {{}, quat_from_euler({radians(-50.0F), radians(40.0F), 0.0F}), {1.0F, 1.0F, 1.0F}}));
    }
    void turn(std::size_t bone, Vec3 axis, float degrees) {
        scene::Transform local = scene.local(bones.at(bone));
        local.rotation = local.rotation * axis_angle(axis, radians(degrees));
        REQUIRE(scene.set_local(bones.at(bone), local));
    }
    Image capture(const scene::Scene& shown) {
        const auto picture = scenes->collect(shown);
        ray::FrameInput input{{160, 160},
                              {0.02F, 0.02F, 0.03F, 1.0F},
                              scene::OrbitCamera({}, 3.4F, 0.5F, 0.3F).view_projection(1.0F),
                              picture.draws};
        input.lighting = picture.lighting;
        auto image = renderer->render_and_capture(input);
        if (!image) {
            FAIL(image.error().describe());
        }
        return std::move(*image.value());
    }
    Image capture() { return capture(scene); }
    /// The same, but bent on the processor and drawn as an ordinary mesh.
    Image expected() {
        scene::Components components = scene.components(pole);
        const auto skinned = scene::skinned_mesh_of(*components.shape, *components.skin->weights);
        geometry::MeshData mesh = skinned.mesh;
        geometry::bend(mesh, skinned.weights, scene::pose_of(scene, pole));
        const auto handle = renderer->create_mesh(mesh).value();
        const auto picture = scenes->collect(scene);
        std::vector<ray::DrawItem> draws(picture.draws.begin(), picture.draws.end());
        draws.front().mesh = handle;
        ray::FrameInput input{{160, 160},
                              {0.02F, 0.02F, 0.03F, 1.0F},
                              scene::OrbitCamera({}, 3.4F, 0.5F, 0.3F).view_projection(1.0F),
                              draws};
        input.lighting = picture.lighting;
        auto image = renderer->render_and_capture(input);
        REQUIRE(image.ok());
        REQUIRE(renderer->destroy_mesh(handle));
        return std::move(*image.value());
    }
};

} // namespace

TEST_CASE("The GPU bends meshes exactly as the processor does, with their shadows") {
    for (const int rounding : {0, 1}) {
        Stage stage(rounding);
        const Image rest = stage.capture();
        scene::Scene plain = stage.scene;
        scene::Components components = plain.components(stage.pole);
        components.skin.reset();
        REQUIRE(plain.set_components(stage.pole, components));
        CHECK(differences(rest, stage.capture(plain)) <= 2); // At rest, bones change nothing.

        stage.turn(1, {1.0F, 0.0F, 0.0F}, 80.0F);
        const Image bent = stage.capture();
        CHECK(differences(bent, rest) > 500);
        CHECK(differences(bent, stage.expected()) <= 2);
        // Every frame can have another pose, and nothing of the last one stays.
        for (int i = 0; i < 4; ++i) {
            stage.turn(0, {0.0F, 0.0F, 1.0F}, 12.0F);
            (void)stage.capture();
        }
        CHECK(differences(stage.capture(), stage.expected()) <= 2);
        check_no_validation_messages(*stage.renderer);
    }
}

TEST_CASE("A bent mesh is not left out where its bones take it") {
    Stage stage;
    // Far away to the side with the object, and back with the bone.
    REQUIRE(stage.scene.set_local(stage.pole, {{50.0F, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}));
    scene::Transform local = stage.scene.local(stage.bones[0]);
    local.position.x -= 50.0F;
    const Image nothing = stage.capture();
    REQUIRE(stage.scene.set_local(stage.bones[0], local));
    CHECK(differences(stage.capture(), nothing) > 500);
    CHECK(differences(stage.capture(), stage.expected()) <= 2);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Weights are shown as colours, and can be painted") {
    Stage stage;
    stage.scenes->weight_view = SceneRenderer::WeightView{stage.scene.id(stage.pole), 1};
    const auto bluer_than_red = [&](const Image& image, std::uint32_t y) {
        const auto pixel = image.at(80, y);
        return static_cast<int>(pixel[2]) - static_cast<int>(pixel[0]);
    };
    Image image = stage.capture();
    CHECK(bluer_than_red(image, 115) > 50); // Below is the other bone.
    CHECK(bluer_than_red(image, 50) < -50);

    // With all weight on one bone, everything is red, without new meshes.
    const std::size_t meshes = stage.renderer->stats().meshes;
    scene::Components components = stage.scene.components(stage.pole);
    std::vector<geometry::PointWeights> weights = *components.skin->weights;
    for (geometry::PointWeights& point : weights) {
        point.set(1, 1.0F);
    }
    components.skin->weights = scene::WeightsRef(weights);
    REQUIRE(stage.scene.set_components(stage.pole, components));
    image = stage.capture();
    CHECK(bluer_than_red(image, 115) < -50);
    CHECK(stage.renderer->stats().meshes == meshes);
    stage.scenes->weight_view.reset();
    stage.turn(1, {1.0F, 0.0F, 0.0F}, 40.0F);
    CHECK(differences(stage.capture(), stage.expected()) <= 2);

    // While it is modeled, it is at rest.
    const Image bent = stage.capture();
    stage.scenes->at_rest = stage.scene.id(stage.pole);
    CHECK(differences(stage.capture(), bent) > 300);
    check_no_validation_messages(*stage.renderer);
}

TEST_CASE("Weights that do not fit are ignored, and wrong calls are errors") {
    Stage stage;
    const Image rest = stage.capture();
    scene::Components components = stage.scene.components(stage.pole);
    components.skin->weights = scene::WeightsRef(std::vector<geometry::PointWeights>(3));
    REQUIRE(stage.scene.set_components(stage.pole, components));
    stage.turn(1, {1.0F, 0.0F, 0.0F}, 80.0F);
    CHECK(differences(stage.capture(), rest) <= 2);

    ray::Renderer& renderer = *stage.renderer;
    const geometry::MeshData mesh = make_shape(scene::Shape::Cube);
    const std::vector<geometry::PointWeights> weights(mesh.vertices.size());
    CHECK_FALSE(renderer.create_mesh(mesh, std::span(weights).first(3)).ok());
    const auto plain = renderer.create_mesh(mesh).value();
    const std::array<Mat4, 1> bones{};
    CHECK_FALSE(renderer.set_pose(plain, bones).ok());
    const auto skinned = renderer.create_mesh(mesh, weights).value();
    CHECK(renderer.set_pose(skinned, bones).ok());
    CHECK_FALSE(renderer.set_pose(skinned, std::vector<Mat4>(geometry::max_bones + 1)).ok());
    CHECK_FALSE(renderer.set_weights(skinned, std::span(weights).first(3)).ok());
    REQUIRE(renderer.destroy_mesh(skinned)); // Before its pose was ever used.
    (void)stage.capture();
    CHECK_FALSE(renderer.set_pose(skinned, bones).ok());
    check_no_validation_messages(renderer);
}

TEST_CASE("Clicks and outlines follow the bones") {
    Stage stage;
    ScenePicker picker;
    const geometry::Ray at_top{{0.0F, 0.7F, 5.0F}, {0.0F, 0.0F, -1.0F}};
    CHECK(picker.pick(stage.scene, at_top)->entity == stage.pole);
    stage.turn(1, {1.0F, 0.0F, 0.0F}, 90.0F); // The upper half now points to +Z.
    CHECK_FALSE(picker.pick(stage.scene, at_top).has_value());
    const geometry::Ray from_above{{0.0F, 5.0F, 0.6F}, {0.0F, -1.0F, 0.0F}};
    CHECK(picker.pick(stage.scene, from_above)->entity == stage.pole);
    float farthest = 0.0F;
    for (const auto& [a, b] : picker.outline(stage.scene, stage.pole, {3.0F, 1.0F, 3.0F})) {
        farthest = std::max({farthest, a.z, b.z});
    }
    CHECK(farthest > 0.7F);
    CHECK(picker.centre(stage.scene, stage.pole).z > 0.2F);
}
