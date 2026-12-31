// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

namespace nf::editor {

std::optional<EffectsPanel::Request> EffectsPanel::draw() {
    std::optional<Request> request;
    if (ImGui::Begin("Nex Particles")) {
        ImGui::TextDisabled("Click an effect to add it. Then change its parts in the inspector.");
        const float button = ui::px(110.0F);
        ImGui::SameLine(
            std::max(ImGui::GetWindowWidth() - button - ui::px(12.0F), ImGui::GetCursorPosX()));
        if (ui::text_button(icon::restart, "Restart", "Lets all effects begin again", false,
                            button)) {
            request = Request{};
        }
        const ImVec2 size{ui::px(92.0F), ui::px(78.0F)};
        const float gap = ui::px(8.0F);
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        for (const scene::Effect effect : scene::all_effects) {
            const ImVec2 low = ImGui::GetCursorScreenPos();
            const char* name = scene::name_of(effect);
            if (ImGui::InvisibleButton(name, size, ImGuiButtonFlags_EnableNav)) {
                request = Request{effect};
            }
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 high{low.x + size.x, low.y + size.y};
            ImDrawList& list = *ImGui::GetWindowDrawList();
            list.AddRectFilled(low, high,
                               ui::packed(hovered ? ui::colour::hover : ui::colour::card),
                               ui::px(8.0F));
            const float large = ImGui::GetFontSize() * 1.8F;
            const ImVec2 symbol =
                ImGui::GetFont()->CalcTextSizeA(large, FLT_MAX, 0.0F, icon_of(effect));
            list.AddText(ImGui::GetFont(), large,
                         {low.x + (size.x - symbol.x) * 0.5F, low.y + ui::px(12.0F)},
                         ui::packed(ui::colour::symbol), icon_of(effect));
            const float width = ImGui::CalcTextSize(name).x;
            list.AddText({low.x + (size.x - width) * 0.5F, high.y - ui::px(24.0F)},
                         ui::packed(ui::colour::text), name);
            if (high.x + gap + size.x < right) {
                ImGui::SameLine(0.0F, gap);
            }
        }
    }
    ImGui::End();
    return request;
}

} // namespace nf::editor
