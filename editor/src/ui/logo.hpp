// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <imgui.h>

namespace nf::editor::ui {

/// How high the logo is, compared with its width.
inline constexpr float logo_height = 0.5333F;

/// Draws the anvil of NEXFORGE, sharp at every size.
void draw_logo(ImDrawList& list, ImVec2 corner, float width, ImU32 colour);

} // namespace nf::editor::ui
