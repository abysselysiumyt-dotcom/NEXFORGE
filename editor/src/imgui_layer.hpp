// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/platform/window.hpp"
#include "nexforge/ray/renderer.hpp"

#include <imgui.h>

#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Connects Dear ImGui to Ray for drawing and to the platform layer for input.
class ImGuiLayer {
  public:
    /// `window` may be null, which leaves out the clipboard and mouse cursors.
    /// `layout_file` is where panel positions are kept. Empty means nowhere.
    ImGuiLayer(ray::Renderer& renderer, platform::Window* window, std::filesystem::path layout_file,
               float scale);
    ImGuiLayer(const ImGuiLayer&) = delete;
    ImGuiLayer& operator=(const ImGuiLayer&) = delete;
    ~ImGuiLayer();

    /// Input takes effect in the next frame.
    void on_event(const platform::Event& event) { waiting_.push_back(event); }
    void begin_frame(ray::Extent extent, float seconds);
    /// Where the panels are now, as text.
    [[nodiscard]] std::string layout() const;
    /// Places the panels as in this file from the next frame on, or as in `text` if there is no
    /// such file. Later changes are saved in the file. Returns false if neither says anything.
    [[nodiscard]] bool use_layout(std::filesystem::path file, std::string text);
    /// The result is valid until the next frame begins.
    [[nodiscard]] Result<ray::UiDrawData> end_frame();

    [[nodiscard]] static ImTextureID texture_id(ray::TextureHandle texture);

  private:
    void feed_events();
    void feed(const platform::Event& event);
    [[nodiscard]] Status update_textures(ImVector<ImTextureData*>& textures);
    void save_layout();

    ray::Renderer& renderer_;
    platform::Window* window_;
    std::filesystem::path layout_file_;
    std::optional<std::string> next_layout_;
    std::string clipboard_; ///< Keeps the text alive that ImGui reads.
    ImGuiContext* context_;
    std::deque<platform::Event> waiting_;
    std::vector<ray::UiCommand> commands_;
    std::vector<ray::UiDrawList> lists_;
};

} // namespace nf::editor
