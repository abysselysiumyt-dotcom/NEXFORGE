// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"
#include "nexforge/editor/keyframes.hpp"

#include <imgui.h>

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace nf::editor {

/// Shows the keys of animated entities over time, and lets the user change them.
class TimelinePanel {
  public:
    /// `game_time` is given while the scene is played. Then nothing can be changed.
    void draw(Document& document, std::optional<double> game_time);

    /// Moves the playhead on while the preview runs.
    void advance(Document& document, float seconds);
    void toggle_preview(const Document& document);
    void stop_preview() { previewing_ = false; }
    [[nodiscard]] bool previewing() const { return previewing_; }

    /// The Delete key then means keys, and never entities, even if no key is selected.
    [[nodiscard]] bool focused() const { return focused_; }
    /// Call instead of draw() while the panel is not there.
    void hide() { focused_ = false; }
    void delete_selected_keys(Document& document);

  private:
    struct Row {
        scene::EntityId entity;
        std::optional<scene::Channel> channel; ///< Nothing for all of them together.
        std::string name;
    };
    /// Turns time into places on the screen and back.
    struct Scale {
        float left = 0.0F;
        float start = 0.0F;
        float pixels_per_second = 100.0F;
        [[nodiscard]] float x(float time) const {
            return left + (time - start) * pixels_per_second;
        }
        [[nodiscard]] float time(float x) const { return start + (x - left) / pixels_per_second; }
    };
    struct KeyDrag {
        scene::Scene before;
        std::vector<KeyRef> keys;
        float grabbed = 0.0F; ///< The time of the key under the mouse.
        float mouse = 0.0F;
        bool moved = false;
    };

    void draw_toolbar(Document& document, float time, bool locked);
    void draw_ruler(Document& document, const Scale& scale, ImVec2 low, ImVec2 high, bool locked);
    void draw_rows(Document& document, const Scale& scale, float names, bool locked);
    void draw_keys(const Document& document, const Scale& scale, const Row& row, float y,
                   float height);
    void use_mouse(Document& document, const Scale& scale, const std::vector<Row>& rows, float top,
                   float height);
    void draw_key_menu(Document& document);
    [[nodiscard]] std::vector<Row> make_rows(const Document& document) const;
    [[nodiscard]] std::vector<KeyRef> keys_of(const Document& document, const Row& row) const;
    [[nodiscard]] bool is_selected(const KeyRef& key) const;
    void apply(Document& document, KeyEdit edit, const std::string& label);
    void forget_missing_keys(const Document& document);
    void zoom(float factor, float around, float width, float length);

    std::vector<KeyRef> selected_;
    std::set<scene::EntityId> unfolded_;
    std::optional<KeyDrag> drag_;
    std::optional<ImVec2> box_from_;
    bool previewing_ = false;
    double preview_time_ = 0.0;
    bool focused_ = false; ///< The user works in this panel.
    float view_start_ = 0.0F;
    float pixels_per_second_ = 0.0F; ///< 0 shows the whole timeline.
};

} // namespace nf::editor
