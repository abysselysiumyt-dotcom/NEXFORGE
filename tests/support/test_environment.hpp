// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/image.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/ray/renderer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace nf::test {

constexpr int skip_exit_code = 77;

/// Set in CI, where a skipped test would hide a broken setup.
inline bool skipping_forbidden() {
    const char* value = std::getenv("NEXFORGE_TEST_NO_SKIP");
    return value != nullptr && std::string(value) == "1";
}

/// Reports why the tests cannot run and returns the process exit code.
inline int skip(const std::string& reason) {
    const bool forbidden = skipping_forbidden();
    std::fprintf(stderr, "%s: %s\n", forbidden ? "FAILED (skipping is forbidden)" : "SKIPPED",
                 reason.c_str());
    return forbidden ? 1 : skip_exit_code;
}

/// Empty when a GPU is usable, otherwise the reason why none is.
inline std::string missing_gpu_reason() {
    const auto gpus = ray::list_gpus();
    if (!gpus) {
        return gpus.error().message;
    }
    const bool usable = std::ranges::any_of(
        gpus.value(), [](const ray::GpuInfo& gpu) { return gpu.rejection_reason.empty(); });
    return usable ? "" : "no usable Vulkan GPU";
}

inline ray::Validation validation_mode() {
    return skipping_forbidden() ? ray::Validation::Required : ray::Validation::IfAvailable;
}

/// The first NEXFORGE triangle, given directly in clip space. Red is at the top,
/// blue on the left and green on the right.
inline geometry::MeshData triangle_mesh() {
    const Vec3 normal{0.0F, 0.0F, 1.0F};
    return {{{{0.0F, -0.6F, 0.5F}, normal, {1.0F, 0.0F, 0.0F}},
             {{-0.6F, 0.6F, 0.5F}, normal, {0.0F, 0.0F, 1.0F}},
             {{0.6F, 0.6F, 0.5F}, normal, {0.0F, 1.0F, 0.0F}}},
            {0, 1, 2}};
}

/// Creates the triangle and an item that draws it unlit.
inline ray::DrawItem add_triangle(ray::Renderer& renderer) {
    ray::DrawItem item;
    item.mesh = renderer.create_mesh(triangle_mesh()).value();
    item.lit = false;
    return item;
}

/// Checks positions and colours of that triangle on a black background.
/// Fractions rather than pixels, so that it works at any size.
inline std::string find_triangle_problem(const Image& image) {
    const auto pixel = [&](double x, double y) {
        return image.at(static_cast<std::uint32_t>(x * image.width),
                        static_cast<std::uint32_t>(y * image.height));
    };
    const auto describe = [](const char* where, const std::array<std::uint8_t, 4>& p) {
        return std::format("{} is ({}, {}, {}, {})", where, p[0], p[1], p[2], p[3]);
    };
    const std::array<std::uint8_t, 4> black{0, 0, 0, 255};
    for (const auto& [x, y] : {std::pair{0.02, 0.02},
                               {0.98, 0.02},
                               {0.02, 0.98},
                               {0.98, 0.98},
                               {0.25, 0.3},
                               {0.75, 0.3},
                               {0.5, 0.15},
                               {0.5, 0.85}}) {
        if (const auto p = pixel(x, y); p != black) {
            return describe(std::format("background at {}, {}", x, y).c_str(), p);
        }
    }
    // Each corner is dominated by its own colour.
    const auto top = pixel(0.5, 0.25);
    const auto right = pixel(0.75, 0.77);
    const auto left = pixel(0.25, 0.77);
    if (top[0] < 200 || top[1] > 130 || top[2] > 130) {
        return describe("top corner", top);
    }
    if (right[1] < 200 || right[0] > 130 || right[2] > 130) {
        return describe("right corner", right);
    }
    if (left[2] < 200 || left[0] > 130 || left[1] > 130) {
        return describe("left corner", left);
    }
    // At the centroid each channel is 1/3 in linear light, which is 156 in sRGB.
    const auto centre = pixel(0.5, 0.6);
    for (std::size_t channel = 0; channel < 3; ++channel) {
        if (centre[channel] < 146 || centre[channel] > 166) {
            return describe("centre", centre);
        }
    }
    return "";
}

} // namespace nf::test
