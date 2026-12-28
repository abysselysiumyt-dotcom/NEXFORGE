// SPDX-License-Identifier: Apache-2.0
#include "../support/test_environment.hpp"

#include <doctest/doctest.h>

using namespace nf;

namespace {

std::unique_ptr<ray::Renderer> make_renderer() {
    ray::RendererDesc desc;
    desc.application_name = "NEXFORGE GPU tests";
    desc.validation = test::validation_mode();
    auto renderer = ray::Renderer::create(desc);
    if (!renderer) {
        FAIL(renderer.error().describe());
    }
    return std::move(renderer).value();
}

void check_no_validation_messages(const ray::Renderer &renderer) {
    const auto stats = renderer.stats();
    if (!stats.validation_active) {
        MESSAGE("The validation layer is not installed, so API use was not checked");
    }
    CHECK(stats.validation_errors == 0);
    CHECK(stats.validation_warnings == 0);
}

} // namespace

TEST_CASE("The triangle is drawn with the right shape and colours") {
    const auto renderer = make_renderer();
    const auto image = renderer->render_and_capture({{320, 240}, {}});
    REQUIRE(image.ok());
    REQUIRE(image.value().has_value());
    CHECK(image.value()->width == 320);
    CHECK(image.value()->height == 240);
    CHECK(test::find_triangle_problem(*image.value()) == "");
    check_no_validation_messages(*renderer);
}

TEST_CASE("The clear colour is linear light, encoded as sRGB") {
    const auto renderer = make_renderer();
    const auto image = renderer->render_and_capture({{64, 64}, {0.5F, 0.0F, 1.0F, 1.0F}});
    REQUIRE(image.ok());
    const auto corner = image.value()->at(0, 0);
    CHECK(std::abs(int{corner[0]} - 188) <= 1);
    CHECK(corner[1] == 0);
    CHECK(corner[2] == 255);
}

TEST_CASE("Many frames and size changes work, and captures stay correct") {
    const auto renderer = make_renderer();
    for (const ray::Extent extent : {ray::Extent{200, 100}, {97, 211}, {640, 480}}) {
        for (int i = 0; i < 5; ++i) {
            const auto outcome = renderer->render({extent, {}});
            REQUIRE(outcome.ok());
            CHECK(outcome.value() == ray::FrameOutcome::Rendered);
        }
        const auto image = renderer->render_and_capture({extent, {}});
        REQUIRE(image.ok());
        CHECK(image.value()->width == extent.width);
        CHECK(test::find_triangle_problem(*image.value()) == "");
    }
    CHECK(renderer->stats().frames_rendered == 18);
    CHECK(renderer->stats().target_rebuilds == 2);
    check_no_validation_messages(*renderer);
}

TEST_CASE("An empty output is skipped and rendering continues afterwards") {
    const auto renderer = make_renderer();
    const auto skipped = renderer->render({{0, 0}, {}});
    REQUIRE(skipped.ok());
    CHECK(skipped.value() == ray::FrameOutcome::Skipped);
    const auto no_image = renderer->render_and_capture({{0, 10}, {}});
    REQUIRE(no_image.ok());
    CHECK_FALSE(no_image.value().has_value());
    CHECK(renderer->render({{32, 32}, {}}).value() == ray::FrameOutcome::Rendered);
    check_no_validation_messages(*renderer);
}

TEST_CASE("A size beyond the GPU's limit is an error, not a crash") {
    const auto renderer = make_renderer();
    const auto outcome = renderer->render({{1U << 30U, 16}, {}});
    REQUIRE_FALSE(outcome.ok());
    CHECK(outcome.error().code == ErrorCode::InvalidArgument);
    CHECK(renderer->render({{32, 32}, {}}).ok());
    check_no_validation_messages(*renderer);
}

TEST_CASE("Two renderers can be used side by side") {
    const auto first = make_renderer();
    const auto second = make_renderer();
    REQUIRE(ray::list_gpus().ok());
    for (int i = 0; i < 3; ++i) {
        CHECK(first->render({{64, 64}, {}}).ok());
        CHECK(second->render({{32, 32}, {}}).ok());
    }
    check_no_validation_messages(*first);
    check_no_validation_messages(*second);
}

TEST_CASE("Asking for a GPU that does not exist is an error") {
    ray::RendererDesc desc;
    desc.gpu_index = 999;
    const auto renderer = ray::Renderer::create(desc);
    REQUIRE_FALSE(renderer.ok());
    CHECK(renderer.error().code == ErrorCode::NotFound);
}
