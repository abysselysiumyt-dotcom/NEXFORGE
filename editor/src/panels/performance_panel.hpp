// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/frame_history.hpp"
#include "nexforge/ray/renderer.hpp"

#include <imgui.h>

namespace nf::editor {

/// Shows how long frames take and what takes the time.
class PerformancePanel {
  public:
    enum class Request { None, StartTest, CancelTest };

    /// `can_test` is false while there is no picture of the scene to test with.
    [[nodiscard]] Request draw(const FrameHistory& history, SpeedTest& test,
                               const ComputerFacts& facts, bool can_test);
    /// Somebody can see it, so it should get something to show.
    [[nodiscard]] bool visible() const { return visible_; }
    /// Call instead of draw() while the panel is not there.
    void hide() { visible_ = false; }

  private:
    [[nodiscard]] Request draw_overview(const FrameSummary& now, SpeedTest& test,
                                        const ComputerFacts& facts, bool can_test) const;

    bool visible_ = false;
};

/// What is known about this computer and the scene. `objects` is their number.
[[nodiscard]] ComputerFacts gather_facts(const ray::Renderer& renderer, std::size_t objects);

} // namespace nf::editor
