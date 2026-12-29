// SPDX-License-Identifier: Apache-2.0
#include "ui/theme.hpp"

#include "embedded/inter_regular.hpp"
#include "embedded/inter_semibold.hpp"
#include "embedded/lucide.hpp"

#include <cstddef>

namespace nf::editor::ui {
namespace {

/// Adds a font with the symbols merged in, so that both can be in one text.
template <std::size_t Size>
ImFont* add_font(const unsigned char (&data)[Size]) {
    ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
    ImFontConfig letters;
    letters.FontDataOwnedByAtlas = false;
    // Inter has signs of its own where Lucide keeps its symbols.
    static constexpr ImWchar private_use[]{0xE000, 0xF8FF, 0};
    letters.GlyphExcludeRanges = private_use;
    // ImGui only reads from this, although its interface does not say so.
    ImFont* font = atlas.AddFontFromMemoryTTF(const_cast<unsigned char*>(data),
                                              static_cast<int>(Size), 15.0F, &letters);
    ImFontConfig symbols;
    symbols.FontDataOwnedByAtlas = false;
    symbols.MergeMode = true;
    symbols.GlyphOffset = {0.0F, 2.5F}; // Centred on the letters instead of on their baseline.
    atlas.AddFontFromMemoryTTF(const_cast<unsigned char*>(lucide), static_cast<int>(sizeof(lucide)),
                               16.0F, &symbols);
    return font;
}

} // namespace

ImFont* bold() {
    const auto& fonts = ImGui::GetIO().Fonts->Fonts;
    return fonts.Size > 1 ? fonts[1] : nullptr;
}

void apply_theme(float scale) {
    ImGui::GetIO().FontDefault = add_font(inter_regular);
    (void)add_font(inter_semibold);

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = {10.0F, 10.0F};
    style.FramePadding = {9.0F, 5.0F};
    style.ItemSpacing = {8.0F, 7.0F};
    style.ItemInnerSpacing = {6.0F, 6.0F};
    style.IndentSpacing = 16.0F;
    style.ScrollbarSize = 11.0F;
    style.GrabMinSize = 8.0F;
    style.WindowRounding = 8.0F;
    style.ChildRounding = 7.0F;
    style.FrameRounding = 6.0F;
    style.PopupRounding = 8.0F;
    style.ScrollbarRounding = 6.0F;
    style.GrabRounding = 5.0F;
    style.TabRounding = 6.0F;
    style.WindowBorderSize = 0.0F;
    style.ChildBorderSize = 0.0F;
    style.PopupBorderSize = 1.0F;
    style.TabBorderSize = 0.0F;
    style.TabBarBorderSize = 0.0F;
    style.TabBarOverlineSize = 2.0F;
    style.DockingSeparatorSize = 4.0F;
    style.SeparatorTextBorderSize = 1.0F;
    style.WindowMenuButtonPosition = ImGuiDir_None;
    style.DisabledAlpha = 0.45F;
    style.ScaleAllSizes(scale);
    style.FontSizeBase = 15.0F;
    style.FontScaleDpi = scale;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = colour::text;
    c[ImGuiCol_TextDisabled] = colour::quiet;
    c[ImGuiCol_WindowBg] = colour::panel;
    c[ImGuiCol_ChildBg] = {0.0F, 0.0F, 0.0F, 0.0F};
    c[ImGuiCol_PopupBg] = {0.129F, 0.136F, 0.155F, 1.0F};
    c[ImGuiCol_Border] = {1.0F, 1.0F, 1.0F, 0.025F};
    c[ImGuiCol_MenuBarBg] = colour::bar;
    c[ImGuiCol_TitleBg] = colour::bar;
    c[ImGuiCol_TitleBgActive] = colour::bar;
    c[ImGuiCol_TitleBgCollapsed] = colour::bar;
    c[ImGuiCol_FrameBg] = colour::field;
    c[ImGuiCol_FrameBgHovered] = {0.095F, 0.100F, 0.115F, 1.0F};
    c[ImGuiCol_FrameBgActive] = {0.110F, 0.116F, 0.133F, 1.0F};
    c[ImGuiCol_Button] = colour::button;
    c[ImGuiCol_ButtonHovered] = colour::hover;
    c[ImGuiCol_ButtonActive] = faded(colour::accent, 0.75F);
    c[ImGuiCol_Header] = faded(colour::accent, 0.24F);
    c[ImGuiCol_HeaderHovered] = {1.0F, 1.0F, 1.0F, 0.022F};
    c[ImGuiCol_HeaderActive] = faded(colour::accent, 0.34F);
    c[ImGuiCol_CheckMark] = colour::accent;
    c[ImGuiCol_SliderGrab] = colour::accent;
    c[ImGuiCol_SliderGrabActive] = colour::accent;
    c[ImGuiCol_Separator] = colour::gap;
    c[ImGuiCol_SeparatorHovered] = faded(colour::accent, 0.7F);
    c[ImGuiCol_SeparatorActive] = colour::accent;
    c[ImGuiCol_ResizeGrip] = {0.0F, 0.0F, 0.0F, 0.0F};
    c[ImGuiCol_ResizeGripHovered] = faded(colour::accent, 0.6F);
    c[ImGuiCol_ResizeGripActive] = colour::accent;
    c[ImGuiCol_ScrollbarBg] = {0.0F, 0.0F, 0.0F, 0.0F};
    c[ImGuiCol_ScrollbarGrab] = {1.0F, 1.0F, 1.0F, 0.055F};
    c[ImGuiCol_ScrollbarGrabHovered] = {1.0F, 1.0F, 1.0F, 0.11F};
    c[ImGuiCol_ScrollbarGrabActive] = {1.0F, 1.0F, 1.0F, 0.18F};
    c[ImGuiCol_Tab] = colour::bar;
    c[ImGuiCol_TabHovered] = colour::hover;
    c[ImGuiCol_TabSelected] = colour::panel;
    c[ImGuiCol_TabSelectedOverline] = colour::accent;
    c[ImGuiCol_TabDimmed] = colour::bar;
    c[ImGuiCol_TabDimmedSelected] = colour::panel;
    c[ImGuiCol_TabDimmedSelectedOverline] = {0.0F, 0.0F, 0.0F, 0.0F};
    c[ImGuiCol_DockingPreview] = faded(colour::accent, 0.5F);
    c[ImGuiCol_DockingEmptyBg] = colour::gap;
    c[ImGuiCol_TextSelectedBg] = faded(colour::accent, 0.35F);
    c[ImGuiCol_DragDropTarget] = colour::accent;
    c[ImGuiCol_NavCursor] = colour::accent;
    c[ImGuiCol_ModalWindowDimBg] = {0.0F, 0.0F, 0.0F, 0.55F};
}

} // namespace nf::editor::ui
