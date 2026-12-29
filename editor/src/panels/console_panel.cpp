// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>

namespace nf::editor {
namespace {

struct Kind {
    const char* icon;
    ImVec4 colour;
};

Kind kind_of(LogLevel level) {
    return level >= LogLevel::Error     ? Kind{icon::error, ui::colour::error}
           : level == LogLevel::Warning ? Kind{icon::warning, ui::colour::warning}
                                        : Kind{icon::info, ui::colour::quiet};
}

} // namespace

void ConsolePanel::update() {
    if (const std::uint64_t revision = log_->revision(); revision != revision_) {
        revision_ = revision;
        records_ = log_->snapshot();
    }
}

const LogRecord* ConsolePanel::latest() {
    update();
    return records_.empty() ? nullptr : &records_.back();
}

void ConsolePanel::draw() {
    if (ImGui::Begin("Console")) {
        update();
        const auto count = [this](auto matches) {
            return std::ranges::count_if(records_,
                                         [&](const LogRecord& r) { return matches(r.level); });
        };
        const auto errors = count([](LogLevel l) { return l >= LogLevel::Error; });
        const auto warnings = count([](LogLevel l) { return l == LogLevel::Warning; });
        const auto infos = std::ssize(records_) - errors - warnings;
        const auto filter = [](const char* symbol, const char* id, auto number, bool& shown,
                               ImVec4 tint) {
            ImGui::PushStyleColor(ImGuiCol_Text, shown ? tint : ui::faded(ui::colour::quiet, 0.5F));
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  shown ? ui::colour::button : ui::faded(ui::colour::button, 0.4F));
            const std::string label = std::format("{}  {}###{}", symbol, number, id);
            if (ImGui::Button(label.c_str())) {
                shown = !shown;
            }
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip("Show or hide %s", id);
            ImGui::SameLine(0.0F, ui::px(4.0F));
        };
        filter(icon::error, "errors", errors, show_errors_, ui::colour::error);
        filter(icon::warning, "warnings", warnings, show_warnings_, ui::colour::warning);
        filter(icon::info, "messages", infos, show_info_, ui::colour::text);
        const float clear = ui::px(28.0F);
        ui::search_field("##search", search_, "Search", -clear - ImGui::GetStyle().ItemSpacing.x);
        ImGui::SameLine();
        if (ui::icon_button({.icon = icon::remove, .id = "clear", .help = "Clear"})) {
            log_->clear();
        }

        if (ImGui::BeginChild("messages")) {
            ImDrawList& list = *ImGui::GetWindowDrawList();
            const float width = ImGui::GetContentRegionAvail().x;
            for (std::size_t i = 0; i < records_.size(); ++i) {
                const LogRecord& record = records_[i];
                const bool shown = record.level >= LogLevel::Error     ? show_errors_
                                   : record.level == LogLevel::Warning ? show_warnings_
                                                                       : show_info_;
                const std::string line = format_record(record);
                if (!shown || (!search_.empty() && line.find(search_) == std::string::npos)) {
                    continue;
                }
                ImGui::PushID(static_cast<int>(i));
                const auto [symbol, tint] = kind_of(record.level);
                const ImVec2 low = ImGui::GetCursorScreenPos();
                const float indent = ui::px(26.0F);
                const float wrap = std::max(width - indent - ui::px(8.0F), ui::px(80.0F));
                const float height =
                    ImGui::CalcTextSize(record.message.c_str(), nullptr, false, wrap).y;
                // The whole line can be copied, for asking somebody for help.
                if (ImGui::Selectable("##line", false, 0, {0.0F, height})) {
                    ImGui::SetClipboardText(line.c_str());
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                    ImGui::SetTooltip("%s\n\nClick to copy", line.c_str());
                }
                list.AddText({low.x + ui::px(2.0F), low.y}, ui::packed(tint), symbol);
                list.AddText(
                    ImGui::GetFont(), ImGui::GetFontSize(), {low.x + indent, low.y},
                    ui::packed(record.level >= LogLevel::Warning ? tint : ui::colour::text),
                    record.message.c_str(), nullptr, wrap);
                ImGui::PopID();
            }
            if (records_.empty()) {
                ui::empty_note(icon::console, "Messages and problems appear here");
            }
            // Follow new messages, unless the user has scrolled up.
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
                ImGui::SetScrollHereY(1.0F);
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

} // namespace nf::editor
