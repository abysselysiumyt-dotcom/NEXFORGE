// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <imgui.h>

/// The look of Studio. Panels take their colours from here and nowhere else.
namespace nf::editor::ui {

/// The colours, from back to front.
namespace colour {
inline constexpr ImVec4 gap{0.055F, 0.058F, 0.067F, 1.0F}; ///< Between the panels.
inline constexpr ImVec4 bar{0.082F, 0.086F, 0.098F, 1.0F}; ///< Menu, tabs and status.
inline constexpr ImVec4 panel{0.114F, 0.120F, 0.136F, 1.0F};
inline constexpr ImVec4 card{0.145F, 0.152F, 0.172F, 1.0F};  ///< Groups inside a panel.
inline constexpr ImVec4 field{0.075F, 0.079F, 0.091F, 1.0F}; ///< Where people type.
inline constexpr ImVec4 button{0.196F, 0.206F, 0.232F, 1.0F};
inline constexpr ImVec4 hover{0.258F, 0.271F, 0.304F, 1.0F};
inline constexpr ImVec4 text{0.910F, 0.918F, 0.937F, 1.0F};
inline constexpr ImVec4 quiet{0.565F, 0.588F, 0.640F, 1.0F};  ///< Labels and hints.
inline constexpr ImVec4 accent{1.000F, 0.498F, 0.200F, 1.0F}; ///< Hot iron: what is active.
inline constexpr ImVec4 key{1.000F, 0.780F, 0.300F, 1.0F};    ///< Keys of animations.
inline constexpr ImVec4 play{0.365F, 0.780F, 0.420F, 1.0F};
inline constexpr ImVec4 warning{1.000F, 0.780F, 0.340F, 1.0F};
inline constexpr ImVec4 error{1.000F, 0.440F, 0.400F, 1.0F};
inline constexpr ImVec4 axis_x{0.940F, 0.340F, 0.330F, 1.0F};
inline constexpr ImVec4 axis_y{0.480F, 0.780F, 0.310F, 1.0F};
inline constexpr ImVec4 axis_z{0.330F, 0.580F, 1.000F, 1.0F};
} // namespace colour

/// Makes a colour see-through. The GPU blends linear light, in which little of a bright colour
/// on a dark one looks like a lot, so this gives less of it.
[[nodiscard]] constexpr ImVec4 faded(ImVec4 colour, float alpha) {
    return {colour.x, colour.y, colour.z, colour.w * alpha * (0.35F + 0.65F * alpha)};
}
[[nodiscard]] inline ImU32 packed(ImVec4 colour) { return ImGui::GetColorU32(colour); }

/// Loads the fonts and sets all colours and sizes. 1.5 means 150%.
void apply_theme(float scale);

/// For titles. Null keeps the current font, so it can be passed to PushFont().
[[nodiscard]] ImFont* bold();

/// One pixel at 100%.
[[nodiscard]] inline float px(float pixels) { return pixels * ImGui::GetFontSize() / 15.0F; }

} // namespace nf::editor::ui
