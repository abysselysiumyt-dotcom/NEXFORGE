// SPDX-License-Identifier: Apache-2.0
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace nf::editor::ui {
namespace {

void centred(ImDrawList& list, ImVec2 low, ImVec2 high, ImU32 colour, const char* text) {
    const ImVec2 size = ImGui::CalcTextSize(text);
    list.AddText({(low.x + high.x - size.x) * 0.5F, (low.y + high.y - size.y) * 0.5F}, colour,
                 text);
}

} // namespace

bool icon_button(const IconButton& button) {
    const float size = px(button.size);
    ImGui::BeginDisabled(!button.enabled);
    const bool pressed =
        ImGui::InvisibleButton(button.id, {size, size}, ImGuiButtonFlags_EnableNav);
    const ImVec2 low = ImGui::GetItemRectMin();
    const ImVec2 high = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    if (button.active) {
        list.AddRectFilled(low, high, packed(faded(button.active_colour, hovered ? 1.0F : 0.88F)),
                           px(6.0F));
    } else if (hovered) {
        list.AddRectFilled(low, high, packed({1.0F, 1.0F, 1.0F, 0.035F}), px(6.0F));
    }
    const ImVec4 tint = button.active || hovered ? colour::text : ImVec4{0.76F, 0.78F, 0.82F, 1.0F};
    centred(list, low, high, packed(tint), button.icon);
    if (button.key != nullptr) {
        const float small = ImGui::GetFontSize() * 0.68F;
        list.AddText(ImGui::GetFont(), small, {high.x - px(8.0F), high.y - small - px(1.0F)},
                     packed(button.active ? colour::text : colour::quiet), button.key);
    }
    ImGui::EndDisabled();
    if (button.help != nullptr &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", button.help);
    }
    return pressed;
}

bool text_button(const char* icon, const char* label, const char* help, bool accent, float width) {
    if (accent) {
        ImGui::PushStyleColor(ImGuiCol_Button, faded(colour::accent, 0.90F));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour::accent);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0F, 1.0F, 1.0F, 1.0F});
        ImGui::PushFont(bold(), 0.0F);
    }
    // What follows ### keeps the identity when the symbol changes.
    const std::string text = std::string(icon) + "  " + label + "###" + label;
    const bool pressed = ImGui::Button(text.c_str(), {width, 0.0F});
    if (accent) {
        ImGui::PopFont();
        ImGui::PopStyleColor(3);
    }
    if (help != nullptr) {
        ImGui::SetItemTooltip("%s", help);
    }
    return pressed;
}

float group_width(int buttons, float size) {
    return static_cast<float>(buttons) * px(size) + static_cast<float>(buttons - 1) * px(2.0F);
}

void begin_group(ImVec2 size) {
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const float edge = px(4.0F);
    ImGui::GetWindowDrawList()->AddRectFilled({low.x - edge, low.y - edge},
                                              {low.x + size.x + edge, low.y + size.y + edge},
                                              packed(faded(colour::bar, 0.92F)), px(9.0F));
}

bool begin_card(const char* icon, const char* title, bool* removed) {
    ImGui::PushID(title);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(10.0F), px(7.0F)});
    ImGui::BeginChild("card", {0.0F, 0.0F},
                      ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGuiStorage& storage = *ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetID("open");
    bool open = storage.GetBool(id, true);
    const float height = ImGui::GetTextLineHeight() + px(6.0F);
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 low = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("title", {width - (removed != nullptr ? px(26.0F) : 0.0F), height},
                               ImGuiButtonFlags_EnableNav)) {
        open = !open;
        storage.SetBool(id, open);
    }
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float y = low.y + px(3.0F);
    list.AddText({low.x, y}, packed(hovered ? colour::text : colour::quiet),
                 open ? icon::down : icon::right);
    list.AddText({low.x + px(20.0F), y}, packed(colour::symbol), icon);
    list.AddText(bold(), ImGui::GetFontSize(), {low.x + px(44.0F), y}, packed(colour::text), title);
    if (removed != nullptr) {
        ImGui::SameLine(0.0F, 0.0F);
        *removed =
            icon_button({.icon = icon::close, .id = "remove", .help = "Remove", .size = 22.0F});
    }
    if (!open) {
        end_card();
    }
    return open;
}

void end_card() {
    ImGui::EndChild();
    ImGui::PopID();
}

namespace {
float label_width = 84.0F; // The interface has one thread.
}

LabelWidth::LabelWidth(float pixels) : before_(label_width) { label_width = pixels; }
LabelWidth::~LabelWidth() { label_width = before_; }

void row(const char* label, float reserved) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine(px(label_width));
    ImGui::SetNextItemWidth(-std::max(reserved, 0.001F));
}

bool edit_vector(const char* id, Vec3& value, float speed, const char* format, float reserved) {
    static constexpr std::array colours{colour::axis_x, colour::axis_y, colour::axis_z};
    const float gap = px(4.0F);
    const float width =
        std::max((ImGui::GetContentRegionAvail().x - reserved - 2.0F * gap) / 3.0F, px(30.0F));
    const std::array numbers{&value.x, &value.y, &value.z};
    bool changed = false;
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(6.0F), ImGui::GetStyle().FramePadding.y});
    for (int axis = 0; axis < 3; ++axis) {
        const auto i = static_cast<std::size_t>(axis);
        if (axis > 0) {
            ImGui::SameLine(0.0F, gap);
        }
        ImGui::PushID(axis);
        ImGui::SetNextItemWidth(width);
        changed |= ImGui::DragFloat("##number", numbers[i], speed, 0.0F, 0.0F, format);
        // A coloured edge says which axis it is, and leaves the space to the number.
        const ImVec2 low = ImGui::GetItemRectMin();
        const ImVec2 high = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled({low.x, low.y + px(4.0F)},
                                                  {low.x + px(2.5F), high.y - px(4.0F)},
                                                  packed(colours[i]), px(1.0F));
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

bool search_field(const char* id, std::string& text, const char* hint, float width) {
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(28.0F), ImGui::GetStyle().FramePadding.y});
    const bool changed = ImGui::InputTextWithHint(id, hint, &text);
    ImGui::PopStyleVar();
    const ImVec2 low = ImGui::GetItemRectMin();
    ImGui::GetWindowDrawList()->AddText(
        {low.x + px(8.0F), low.y + ImGui::GetStyle().FramePadding.y}, packed(colour::quiet),
        icon::search);
    return changed;
}

void empty_note(const char* icon, const char* text) {
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float wrap = std::min(space.x - px(16.0F), px(300.0F));
    if (wrap < px(60.0F)) {
        return;
    }
    const ImVec2 size = ImGui::CalcTextSize(text, nullptr, false, wrap);
    const float big = ImGui::GetFontSize() * 1.8F;
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const float height = big + px(10.0F) + size.y;
    const float top = corner.y + std::max((space.y - height) * 0.45F, px(4.0F));
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddText(ImGui::GetFont(), big, {corner.x + (space.x - big) * 0.5F, top},
                 packed(faded(colour::quiet, 0.55F)), icon);
    list.AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                 {corner.x + (space.x - size.x) * 0.5F, top + big + px(10.0F)},
                 packed(colour::quiet), text, nullptr, wrap);
}

void fitted_text(ImDrawList& list, ImVec2 position, float width, ImU32 colour, const char* text) {
    const char* end = text + std::strlen(text);
    if (ImGui::CalcTextSize(text, end).x > width) {
        const float dots = ImGui::CalcTextSize("...").x;
        const char* fits = text;
        ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), std::max(width - dots, 1.0F), 0.0F,
                                        text, end, &fits);
        const std::string shortened = std::string(text, fits) + "...";
        list.AddText(position, colour, shortened.c_str());
        return;
    }
    list.AddText(position, colour, text, end);
}

} // namespace nf::editor::ui
