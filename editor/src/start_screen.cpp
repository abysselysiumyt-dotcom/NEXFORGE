// SPDX-License-Identifier: Apache-2.0
#include "start_screen.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/project/project.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <system_error>
#include <utility>

namespace nf::editor {
namespace {

namespace fs = std::filesystem;

fs::path documents_folder() {
    std::error_code error;
    if (const auto home = platform::home_directory()) {
        const fs::path documents = home.value() / "Documents";
        return fs::is_directory(documents, error) ? documents : home.value();
    }
    return fs::current_path(error);
}

} // namespace

std::optional<StartScreen::Choice> StartScreen::draw(Settings& settings, bool& settings_changed) {
    std::optional<Choice> choice;
    if (location_.empty()) {
        location_ = display_path(documents_folder() / "NEXFORGE Projects");
    }
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport.WorkPos);
    ImGui::SetNextWindowSize(viewport.WorkSize);
    ImGui::Begin("Start", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    const float unit = ImGui::GetFontSize();
    const float width = std::min(unit * 60.0F, viewport.WorkSize.x - unit * 2.0F);
    ImGui::SetCursorPos({(viewport.WorkSize.x - width) * 0.5F, viewport.WorkSize.y * 0.12F});
    ImGui::BeginChild("content", {width, 0.0F});

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.2F);
    ImGui::TextUnformatted("NEXFORGE Studio");
    ImGui::PopFont();
    ImGui::TextDisabled("Create without limits. Build without boundaries.");
    ImGui::Dummy({0.0F, unit});
    if (!problem_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0F, 0.45F, 0.40F, 1.0F});
        ImGui::TextWrapped("%s", problem_.c_str());
        ImGui::PopStyleColor();
        ImGui::Dummy({0.0F, unit * 0.5F});
    }

    const float column = (width - unit * 2.0F) * 0.5F;
    ImGui::BeginChild("new", {column, 0.0F});
    ImGui::SeparatorText("New project");
    ImGui::TextUnformatted("Name");
    ImGui::SetNextItemWidth(-1.0F);
    const bool entered = ImGui::InputText("##name", &name_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::TextUnformatted("Create it in");
    const float browse = unit * 5.5F;
    ImGui::SetNextItemWidth(-browse - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputText("##location", &location_);
    ImGui::SameLine();
    if (ImGui::Button("Browse...", {browse, 0.0F})) {
        std::error_code error;
        const fs::path typed = path_from_utf8(location_);
        browser_.show(FileBrowser::Mode::Folder,
                      fs::is_directory(typed, error) ? typed : documents_folder());
    }
    const auto wrong = project::file_name_problem(name_);
    ImGui::Dummy({0.0F, unit * 0.3F});
    ImGui::BeginDisabled(wrong.has_value());
    if ((ImGui::Button("Create project", {-1.0F, unit * 2.2F}) || entered) && !wrong) {
        choice =
            Choice{Choice::Kind::Create, path_from_utf8(location_) / path_from_utf8(name_), name_};
    }
    ImGui::EndDisabled();
    if (wrong) {
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextDisabled("%s", wrong->c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy({0.0F, unit});
    ImGui::SeparatorText("Existing project");
    if (ImGui::Button("Open project...", {-1.0F, unit * 2.2F})) {
        browser_.show(FileBrowser::Mode::Project,
                      settings.recent_projects.empty()
                          ? documents_folder()
                          : settings.recent_projects.front().parent_path());
    }
    ImGui::Dummy({0.0F, unit * 0.3F});
    if (ImGui::Button("Continue without a project", {-1.0F, 0.0F})) {
        choice = Choice{Choice::Kind::WithoutProject, {}, {}};
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0F, unit * 2.0F);
    ImGui::BeginChild("recent", {column, 0.0F});
    ImGui::SeparatorText("Recent projects");
    if (settings.recent_projects.empty()) {
        ImGui::TextDisabled("Projects that you open appear here");
    }
    std::optional<fs::path> forget;
    for (const fs::path& folder : settings.recent_projects) {
        ImGui::PushID(display_path(folder).c_str());
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##open", false, 0, {0.0F, unit * 2.6F})) {
            choice = Choice{Choice::Kind::Open, folder, {}};
        }
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Remove from this list")) {
                forget = folder;
            }
            ImGui::EndPopup();
        }
        ImDrawList& list = *ImGui::GetWindowDrawList();
        list.AddText({corner.x + unit * 0.4F, corner.y + unit * 0.2F},
                     ImGui::GetColorU32(ImGuiCol_Text), display_path(folder.filename()).c_str());
        list.AddText({corner.x + unit * 0.4F, corner.y + unit * 1.35F},
                     ImGui::GetColorU32(ImGuiCol_TextDisabled),
                     display_path(folder.parent_path()).c_str());
        ImGui::PopID();
    }
    if (forget) {
        settings.remove_recent(*forget);
        settings_changed = true;
    }
    ImGui::EndChild();
    ImGui::EndChild();

    const FileBrowser::Mode mode = browser_.mode();
    if (const auto chosen = browser_.draw()) {
        if (mode == FileBrowser::Mode::Folder) {
            location_ = display_path(*chosen);
        } else {
            choice = Choice{Choice::Kind::Open, *chosen, {}};
        }
    }
    ImGui::End();
    if (choice) {
        problem_.clear();
    }
    return choice;
}

} // namespace nf::editor
