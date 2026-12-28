// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "../support/test_environment.hpp"

#include <doctest/doctest.h>

namespace nf::test {

inline std::unique_ptr<ray::Renderer> make_renderer() {
    ray::RendererDesc desc;
    desc.application_name = "NEXFORGE GPU tests";
    desc.validation = validation_mode();
    auto renderer = ray::Renderer::create(desc);
    if (!renderer) {
        FAIL(renderer.error().describe());
    }
    return std::move(renderer).value();
}

inline void check_no_validation_messages(const ray::Renderer& renderer) {
    const auto stats = renderer.stats();
    if (!stats.validation_active) {
        MESSAGE("The validation layer is not installed, so API use was not checked");
    }
    CHECK(stats.validation_errors == 0);
    CHECK(stats.validation_warnings == 0);
}

} // namespace nf::test
