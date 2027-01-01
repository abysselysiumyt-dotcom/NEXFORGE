// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "ui/icons.hpp"
#include "ui/theme.hpp"

#include <string>

/// Pieces that several panels are made of.
namespace nf::editor::ui {

struct IconButton {
    const char* icon;
    const char* id; ///< Unique in its window, and never shown.
    const char* help;
    bool active = false;
    bool enabled = true;
    ImVec4 active_colour = colour::accent;
    const char* key = nullptr; ///< A small letter in the corner, for the shortcut.
    float size = 28.0F;        ///< In px().
};
/// A square button with a symbol, without a background until the mouse is over it.
bool icon_button(const IconButton& button);

/// A button with a symbol and a word.
bool text_button(const char* icon, const char* label, const char* help = nullptr,
                 bool accent = false, float width = 0.0F);

/// Draws a rounded background behind buttons that belong together. Give the size of the
/// contents. The next widget goes inside.
void begin_group(ImVec2 size);
/// The width of so many icon buttons in a group.
[[nodiscard]] float group_width(int buttons, float size = 28.0F);

/// A foldable card with a title. `removed` gets a small button to take it away, unless null.
/// Call end_card() if it returns true.
bool begin_card(const char* icon, const char* title, bool* removed = nullptr);
void end_card();

/// A label on the left with the next widget filling the rest of the row, except for
/// `reserved` pixels on the right.
void row(const char* label, float reserved = 0.0F);
/// Gives the labels of row() more room, until the end of the block.
class LabelWidth {
  public:
    explicit LabelWidth(float pixels);
    ~LabelWidth();
    LabelWidth(const LabelWidth&) = delete;
    LabelWidth& operator=(const LabelWidth&) = delete;

  private:
    float before_;
};

/// Three numbers with X, Y and Z in the colours of the axes. Fills the row like row().
bool edit_vector(const char* id, Vec3& value, float speed, const char* format, float reserved);

/// A text field with a magnifier.
bool search_field(const char* id, std::string& text, const char* hint, float width);

/// Quiet text in the middle of the space that is left, over several lines.
void empty_note(const char* icon, const char* text);

/// Shows the text on one line, and shortens it at the end if it does not fit.
void fitted_text(ImDrawList& list, ImVec2 position, float width, ImU32 colour, const char* text);

} // namespace nf::editor::ui
