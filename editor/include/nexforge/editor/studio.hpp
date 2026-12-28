// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/log.hpp"
#include "nexforge/editor/document.hpp"
#include "nexforge/platform/window.hpp"
#include "nexforge/ray/renderer.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace nf::editor {

struct StudioDesc {
    /// Must outlive the Studio. The window may be null, for tests.
    ray::Renderer* renderer = nullptr;
    platform::Window* window = nullptr;
    /// Shown in the console panel.
    std::shared_ptr<MemorySink> log;
    /// Where the panel layout is kept. Empty means nowhere.
    std::filesystem::path layout_file;
    /// Size of text and controls. 1.5 means 150%.
    float scale = 1.0F;
};

/// The whole editor interface. It gets events, and returns pictures to draw.
class Studio {
  public:
    [[nodiscard]] static Result<std::unique_ptr<Studio>> create(const StudioDesc& desc);

    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;
    ~Studio();

    void on_event(const platform::Event& event);
    /// The result is valid until the next call. `seconds` is the time since the last one.
    [[nodiscard]] Result<ray::FrameInput> frame(ray::Extent extent, float seconds);

    [[nodiscard]] Document& document();
    /// Replaces the document without asking about unsaved changes.
    [[nodiscard]] Status open(const std::filesystem::path& path);

    /// For the window's title bar.
    [[nodiscard]] std::string title() const;
    /// The user wants to leave, and has decided about unsaved changes.
    [[nodiscard]] bool should_close() const;

  private:
    class Impl;
    explicit Studio(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace nf::editor
