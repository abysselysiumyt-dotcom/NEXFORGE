// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/log.hpp"
#include "nexforge/editor/document.hpp"
#include "nexforge/editor/settings.hpp"
#include "nexforge/platform/window.hpp"
#include "nexforge/project/project.hpp"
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
    /// Where settings and recovery copies are kept. Empty means nowhere.
    std::filesystem::path settings_folder;
    /// Begin with the start screen instead of an empty scene.
    bool start_screen = false;
    /// How often unsaved changes are copied, in seconds.
    float recovery_interval = 60.0F;
    /// Size of text and controls. 1.5 means 150%.
    float scale = 1.0F;
    /// Used until the user chooses one. Without it, it depends on the graphics card.
    std::optional<PictureQuality> quality = {};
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
    /// What the panels work on right now: the scene, or an effect that is open in its tab.
    [[nodiscard]] Document& edited_document();
    /// Opens a scene, a project file or a project's folder, without asking about unsaved
    /// changes.
    [[nodiscard]] Status open(const std::filesystem::path& path);
    /// Null when no project is open.
    [[nodiscard]] const project::Project* project() const;

    /// The scene is being played. The document cannot be changed by the user then.
    [[nodiscard]] bool playing() const;
    /// What the viewport shows: the document's scene, or the one that is played.
    [[nodiscard]] const scene::Scene& shown_scene() const;

    /// For the window's title bar.
    [[nodiscard]] std::string title() const;
    /// The user wants to leave, and has decided about unsaved changes.
    [[nodiscard]] bool should_close() const;
    /// Something moves by itself, so frames should follow each other without pauses.
    [[nodiscard]] bool animating() const;

  private:
    class Impl;
    explicit Studio(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace nf::editor
