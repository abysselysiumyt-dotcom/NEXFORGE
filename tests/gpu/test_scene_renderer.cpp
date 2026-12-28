// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include "gpu_test.hpp"

#include "nexforge/scene/orbit_camera.hpp"

using namespace nf;
using test::check_no_validation_messages;
using test::make_renderer;

TEST_CASE("A scene is drawn with its hierarchy, shapes and colours") {
    const auto renderer = make_renderer();
    auto scene_renderer = SceneRenderer::create(*renderer);
    REQUIRE(scene_renderer.ok());

    scene::Scene scene;
    const auto group = scene.create("Group"); // Has no shape, so it is not drawn.
    const auto cube = scene.create("Cube", group);
    const auto sphere = scene.create("Sphere", group);
    REQUIRE(scene.set_local(group, {{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());
    REQUIRE(scene.set_local(cube, {{-1.0F, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());
    REQUIRE(scene.set_local(sphere, {{1.0F, 0.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}).ok());
    REQUIRE(
        scene.set_shape(cube, scene::ShapeComponent{scene::Shape::Cube, {1.0F, 0.0F, 0.0F}}).ok());
    REQUIRE(scene.set_shape(sphere, scene::ShapeComponent{scene::Shape::Sphere, {0.0F, 1.0F, 0.0F}})
                .ok());

    const auto draws = scene_renderer.value()->collect(scene);
    REQUIRE(draws.size() == 2);
    // Looks at the origin from 5 m away. The group is 1 m above it.
    const Mat4 camera = scene::OrbitCamera({}, 5.0F, 0.0F, 0.0F).view_projection(1.0F);
    const auto image = renderer->render_and_capture({{200, 200}, {}, camera, draws});
    REQUIRE(image.ok());
    const auto pixel = [&](Vec3 world) {
        const Vec3 p = transform_point(camera, world);
        return image.value()->at(static_cast<std::uint32_t>((p.x + 1.0F) * 100.0F),
                                 static_cast<std::uint32_t>((p.y + 1.0F) * 100.0F));
    };
    const auto on_cube = pixel({-1.0F, 1.0F, 0.0F});
    CHECK(on_cube[0] > 100);
    CHECK(on_cube[1] == 0);
    const auto on_sphere = pixel({1.0F, 1.0F, 0.0F});
    CHECK(on_sphere[0] == 0);
    CHECK(on_sphere[1] > 100);
    CHECK(pixel({0.0F, 0.0F, 0.0F}) == std::array<std::uint8_t, 4>{0, 0, 0, 255});

    scene.destroy(group);
    CHECK(scene_renderer.value()->collect(scene).empty());

    CHECK(renderer->stats().meshes == 3);
    scene_renderer = make_error(ErrorCode::NotFound, "replaced, which destroys it");
    CHECK(renderer->stats().meshes == 0);
    check_no_validation_messages(*renderer);
}
