// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

namespace nf::editor {

void ConsolePanel::draw() {
    if (ImGui::Begin("Console")) {
        if (ImGui::Button("Clear")) {
            log_->clear();
        }
        ImGui::SameLine();
        ImGui::Checkbox("Info", &show_info_);
        ImGui::SameLine();
        ImGui::Checkbox("Warnings", &show_warnings_);
        ImGui::SameLine();
        ImGui::Checkbox("Errors", &show_errors_);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0F);
        ImGui::InputTextWithHint("##search", "Search", &search_);
        ImGui::Separator();

        if (const std::uint64_t revision = log_->revision(); revision != revision_) {
            revision_ = revision;
            records_ = log_->snapshot();
        }
        if (ImGui::BeginChild("messages", {}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
            for (const LogRecord& record : records_) {
                const bool shown = record.level >= LogLevel::Error     ? show_errors_
                                   : record.level == LogLevel::Warning ? show_warnings_
                                                                       : show_info_;
                const std::string line = format_record(record);
                if (!shown || (!search_.empty() && line.find(search_) == std::string::npos)) {
                    continue;
                }
                const ImVec4 colour =
                    record.level >= LogLevel::Error     ? ImVec4{1.0F, 0.45F, 0.40F, 1.0F}
                    : record.level == LogLevel::Warning ? ImVec4{1.0F, 0.80F, 0.35F, 1.0F}
                                                        : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                ImGui::PushStyleColor(ImGuiCol_Text, colour);
                ImGui::TextUnformatted(line.c_str());
                ImGui::PopStyleColor();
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
