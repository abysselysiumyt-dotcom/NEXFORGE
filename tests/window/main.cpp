// SPDX-License-Identifier: Apache-2.0
#include "../support/test_environment.hpp"
#include "nexforge/platform/window.hpp"

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

int main(int argc, char** argv) {
    nf::default_logger().add_sink(std::make_shared<nf::ConsoleSink>());
    if (const auto platform = nf::platform::Platform::create(); !platform) {
        return nf::test::skip(platform.error().message);
    }
    if (const std::string reason = nf::test::missing_gpu_reason(); !reason.empty()) {
        return nf::test::skip(reason);
    }
    return doctest::Context(argc, argv).run();
}
