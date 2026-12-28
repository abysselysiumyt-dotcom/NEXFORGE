// SPDX-License-Identifier: Apache-2.0
#include "../support/test_environment.hpp"
#include "nexforge/platform/window.hpp"

#include <doctest/doctest.h>

#include <array>
#include <chrono>

using namespace nf;

namespace {

struct Fixture {
    std::unique_ptr<platform::Platform> platform;
    std::unique_ptr<platform::Window> window;
    std::unique_ptr<ray::Renderer> renderer;
    std::array<ray::DrawItem, 1> draws;

    Fixture() {
        platform = std::move(platform::Platform::create()).value();
        window = std::move(platform->create_window({"NEXFORGE test", {320, 240}, true})).value();
        ray::RendererDesc desc;
        desc.surface = window.get();
        desc.validation = test::validation_mode();
        auto created = ray::Renderer::create(desc);
        if (!created) {
            FAIL(created.error().describe());
        }
        renderer = std::move(created).value();
        draws = {test::add_triangle(*renderer)};
    }

    [[nodiscard]] ray::FrameInput input() const {
        const auto size = window->framebuffer_size();
        return {{size.width, size.height}, {}, {}, draws};
    }
};

} // namespace

TEST_CASE_FIXTURE(Fixture, "The triangle is presented in a window") {
    for (int i = 0; i < 10; ++i) {
        platform->poll_events();
        REQUIRE(renderer->render(input()).ok());
    }
    const auto image = renderer->render_and_capture(input());
    if (!image && image.error().code == ErrorCode::Unsupported) {
        MESSAGE("This driver does not support capturing windows");
    } else {
        REQUIRE(image.ok());
        REQUIRE(image.value().has_value());
        CHECK(test::find_triangle_problem(*image.value()) == "");
    }
    CHECK(renderer->stats().validation_errors == 0);
    CHECK(renderer->stats().validation_warnings == 0);
}

TEST_CASE_FIXTURE(Fixture, "Resizing the window resizes the output") {
    REQUIRE(renderer->render(input()).ok());
    (void)window->take_events();
    const auto before = window->framebuffer_size();
    window->set_size({500, 300});

    // The window system resizes in its own time.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool resized = false;
    while (!resized && std::chrono::steady_clock::now() < deadline) {
        platform->wait_events(std::chrono::milliseconds(20));
        for (const auto& event : window->take_events()) {
            resized |= std::holds_alternative<platform::FramebufferResized>(event);
        }
        REQUIRE(renderer->render(input()).ok());
    }
    REQUIRE(resized);
    CHECK(window->framebuffer_size() != before);

    for (int i = 0; i < 5; ++i) {
        platform->poll_events();
        REQUIRE(renderer->render(input()).ok());
    }
    const auto image = renderer->render_and_capture(input());
    if (image.ok()) {
        const auto size = window->framebuffer_size();
        CHECK(image.value()->width == size.width);
        CHECK(image.value()->height == size.height);
        CHECK(test::find_triangle_problem(*image.value()) == "");
    }
    CHECK(renderer->stats().target_rebuilds >= 1);
    CHECK(renderer->stats().validation_errors == 0);
}

TEST_CASE("A window keeps the window system alive after its Platform is gone") {
    auto platform = std::move(platform::Platform::create()).value();
    const auto window =
        std::move(platform->create_window({"NEXFORGE test", {64, 64}, false})).value();
    platform.reset();
    CHECK(window->framebuffer_size().width > 0);
}

TEST_CASE("A window without area is refused") {
    const auto platform = std::move(platform::Platform::create()).value();
    const auto window = platform->create_window({"NEXFORGE test", {0, 100}, false});
    REQUIRE_FALSE(window.ok());
    CHECK(window.error().code == ErrorCode::InvalidArgument);
}
