// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/material_editor.hpp"
#include "nexforge/scene_renderer/material_cache.hpp"

#include <imgui.h>

#include <filesystem>
#include <optional>
#include <string>

namespace nf::editor {

/// Drags a picture of the project, given as its path.
inline constexpr const char* picture_payload = "NEXFORGE_PICTURE";

/// The large area where the nodes of a material are placed and connected.
class MaterialGraphView {
  public:
    /// Fills the rest of the window. `material` is null while it cannot be drawn.
    void draw(MaterialEditor& editor, MaterialCache& cache, const MaterialCache::Material* material,
              const std::string& name);

    /// Shows all nodes, or only the selected ones.
    void show_all(bool selected = false) { wanted_ = selected ? Wanted::Selected : Wanted::All; }
    /// Keys without a text field, such as Delete. Call while nothing else wants them.
    void keys(MaterialEditor& editor);
    /// Opens the list of nodes in the middle.
    void open_menu() { menu_wanted_ = true; }
    /// A picture that was dropped here, and where.
    struct Drop {
        std::filesystem::path file;
        Vec2 place;
    };
    [[nodiscard]] std::optional<Drop> take_drop() { return std::exchange(drop_, std::nullopt); }
    /// What went wrong with the last line that was drawn.
    [[nodiscard]] std::string take_message() { return std::exchange(message_, {}); }

  private:
    enum class Wanted { Nothing, All, Selected };
    enum class Doing { Nothing, Moving, Selecting, Linking, Panning, Resizing };
    struct PinAt {
        material::NodeId node = 0;
        std::size_t pin = 0;
        bool input = false;
        friend bool operator==(const PinAt&, const PinAt&) = default;
    };

    [[nodiscard]] ImVec2 to_screen(Vec2 p) const;
    [[nodiscard]] Vec2 to_graph(ImVec2 p) const;
    [[nodiscard]] std::optional<PinAt> pin_under(const MaterialEditor& editor, ImVec2 mouse) const;
    [[nodiscard]] material::NodeId node_under(const MaterialEditor& editor, ImVec2 mouse) const;
    /// The node whose arrow is there, which hides what is not connected.
    [[nodiscard]] material::NodeId arrow_under(const MaterialEditor& editor, ImVec2 mouse) const;
    void fit(const MaterialEditor& editor);
    void handle_mouse(MaterialEditor& editor, bool hovered);
    void finish_link(MaterialEditor& editor, ImVec2 mouse);
    void draw_background(ImDrawList& list) const;
    void draw_links(ImDrawList& list, const MaterialEditor& editor) const;
    void draw_comment(ImDrawList& list, const MaterialEditor& editor,
                      const material::Node& node) const;
    void draw_node(ImDrawList& list, const MaterialEditor& editor, MaterialCache& cache,
                   const material::Node& node, const std::string& problem) const;
    void draw_menu(MaterialEditor& editor);
    void add_by_key(MaterialEditor& editor, Vec2 place, bool& done);

    ImVec2 low_{};
    ImVec2 size_{};
    Vec2 corner_{-900.0F, -300.0F}; ///< Of the graph, at the top left.
    float zoom_ = 1.0F;
    float scale_ = 1.0F; ///< Pixels on the screen for one of the graph.
    Wanted wanted_ = Wanted::All;

    Doing doing_ = Doing::Nothing;
    ImVec2 from_{}; ///< Where the mouse went down.
    Vec2 from_graph_;
    std::set<material::NodeId> selected_before_;
    PinAt link_from_;
    material::NodeId resizing_ = 0;
    std::optional<PinAt> hovered_pin_;
    std::string name_; ///< Of the material, for the output node.

    bool menu_wanted_ = false;
    std::string search_;
    Vec2 menu_place_;
    std::optional<MaterialEditor::OpenEnd> open_end_;
    std::optional<Drop> drop_;
    std::string message_;
};

[[nodiscard]] ImVec4 colour_of(material::Category category);

} // namespace nf::editor
