// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/platform/window.hpp"
#include "nexforge/ray/renderer.hpp"

#include <filesystem>
#include <string>

namespace nf::examples {

/// What one example adds to the shared window and frame loop.
class Example {
  public:
    Example() = default;
    Example(const Example&) = delete;
    Example& operator=(const Example&) = delete;
    virtual ~Example() = default;

    [[nodiscard]] virtual std::string title() const = 0;
    /// Shown by --help. Should mention the controls.
    [[nodiscard]] virtual std::string description() const = 0;

    /// Called before setup() when a file is named on the command line.
    [[nodiscard]] virtual Status set_file(const std::filesystem::path& /*file*/) {
        return make_error(ErrorCode::InvalidArgument, "This program does not open files");
    }
    /// Called once, before the first frame.
    [[nodiscard]] virtual Status setup(ray::Renderer& renderer) = 0;
    /// Called after the last frame, also after an error. Release everything that uses
    /// the renderer here.
    virtual void teardown() {}
    /// `extent` is the current output size in pixels.
    virtual void on_event(const platform::Event& /*event*/, ray::Extent /*extent*/) {}
    /// Describes the next frame. The draw list must stay valid until the next call.
    [[nodiscard]] virtual ray::FrameInput frame(ray::Extent extent) = 0;
};

/// Runs an example as a whole program and returns its exit code.
[[nodiscard]] int run_example(int argc, char** argv, Example& example);

} // namespace nf::examples
