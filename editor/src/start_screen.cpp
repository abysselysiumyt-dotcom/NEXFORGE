// SPDX-License-Identifier: Apache-2.0
#include "start_screen.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/project/project.hpp"

#include "ui/logo.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <chrono>
#include <format>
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

/// How long ago somebody worked on a project, in words.
std::string age_of(const fs::path& folder) {
    std::error_code error;
    const auto time = fs::last_write_time(folder / "project.nexforge", error);
    if (error) {
        return "Not found";
    }
    const auto age = fs::file_time_type::clock::now() - time;
    const auto days = std::chrono::duration_cast<std::chrono::hours>(age).count() / 24;
    return days < 1 ? "Today" : days == 1 ? "Yesterday" : std::format("{} days ago", days);
}

/// A plain that glows at the horizon, like the grid of the viewport.
void draw_landscape(ImDrawList& list, ImVec2 low, ImVec2 high) {
    const float width = high.x - low.x;
    const float height = high.y - low.y;
    const float horizon = low.y + height * 0.46F;
    const ImU32 night = ui::packed({0.032F, 0.036F, 0.050F, 1.0F});
    const ImU32 dusk = ui::packed({0.050F, 0.110F, 0.260F, 1.0F});
    const ImU32 ground = ui::packed({0.040F, 0.045F, 0.062F, 1.0F});
    list.AddRectFilledMultiColor(low, {high.x, horizon}, night, night, dusk, dusk);
    list.AddRectFilledMultiColor({low.x, horizon}, high, dusk, dusk, ground, ground);
    list.PushClipRect(low, high, true);
    const ImVec2 centre{low.x + width * 0.62F, horizon};
    // Lines to the horizon, and lines along it that come closer together far away.
    for (int i = -24; i <= 24; ++i) {
        const float x = centre.x + static_cast<float>(i) * width * 0.16F;
        list.AddLine({centre.x + static_cast<float>(i) * width * 0.012F, horizon}, {x, high.y},
                     ui::packed(ui::faded(ui::colour::accent, 0.11F)), ui::px(1.0F));
    }
    for (int i = 1; i < 16; ++i) {
        const float depth = 1.0F / static_cast<float>(i);
        const float y = horizon + (high.y - horizon) * depth;
        list.AddLine({low.x, y}, {high.x, y},
                     ui::packed(ui::faded(ui::colour::accent, 0.03F + 0.13F * depth)),
                     ui::px(1.0F));
    }
    // The light behind the horizon, from many faint discs so that no edge is visible.
    list.PushClipRect(low, {high.x, horizon}, true);
    constexpr int discs = 70;
    for (int disc = discs; disc > 0; --disc) {
        const float part = static_cast<float>(disc) / static_cast<float>(discs);
        list.AddCircleFilled(centre, part * part * width * 1.1F,
                             ui::packed(ui::faded(ui::colour::accent, 0.0055F)), 96);
    }
    list.PopClipRect();
    list.AddLine({low.x, horizon}, {high.x, horizon},
                 ui::packed(ui::faded(ui::colour::accent, 0.55F)), ui::px(1.5F));
    list.PopClipRect();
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::Begin("Start", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    const float unit = ui::px(1.0F);
    const ImVec2 size = viewport.WorkSize;
    const ImVec2 corner = viewport.WorkPos;
    const float side = std::clamp(size.x * 0.46F, 0.0F, std::max(size.x - 520.0F * unit, 0.0F));
    ImDrawList& list = *ImGui::GetWindowDrawList();
    if (side > 260.0F * unit) {
        draw_landscape(list, corner, {corner.x + side, corner.y + size.y});
        const float big = ImGui::GetFontSize() * 2.9F;
        const float x = corner.x + 48.0F * unit;
        float y = corner.y + size.y * 0.13F;
        const float anvil = 150.0F * unit;
        ui::draw_logo(list, {x, y}, anvil, ui::packed(ui::colour::text));
        y += anvil * ui::logo_height + 26.0F * unit;
        list.AddText(ui::bold(), big, {x, y}, ui::packed(ui::colour::text), "NEXFORGE");
        y += big * 1.25F;
        list.AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.2F, {x, y},
                     ui::packed(ui::faded(ui::colour::text, 0.75F)),
                     "Create without limits. Build without boundaries.", nullptr,
                     side - 80.0F * unit);
    }

    const float width = std::min(size.x - side - 48.0F * unit, 620.0F * unit);
    ImGui::SetCursorPos({side + (size.x - side - width) * 0.5F, size.y * 0.09F});
    ImGui::BeginChild("content", {width, size.y * 0.88F}, 0, ImGuiWindowFlags_NoScrollbar);
    const auto title = [](const char* text) {
        ImGui::PushFont(ui::bold(), ImGui::GetStyle().FontSizeBase * 1.25F);
        ImGui::TextUnformatted(text);
        ImGui::PopFont();
    };
    if (!problem_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::error);
        ImGui::TextWrapped("%s  %s", icon::error, problem_.c_str());
        ImGui::PopStyleColor();
        ImGui::Dummy({0.0F, 6.0F * unit});
    }

    title("New project");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::colour::card);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0F * unit, 14.0F * unit});
    ImGui::BeginChild("new", {0.0F, 0.0F},
                      ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ui::row("Name");
    const bool entered = ImGui::InputText("##name", &name_, ImGuiInputTextFlags_EnterReturnsTrue);
    const float browse = 32.0F * unit;
    ui::row("Folder", browse + ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputText("##location", &location_);
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::folder, .id = "browse", .help = "Choose a folder"})) {
        std::error_code error;
        const fs::path typed = path_from_utf8(location_);
        browser_.show(FileBrowser::Mode::Folder,
                      fs::is_directory(typed, error) ? typed : documents_folder());
    }
    const auto wrong = project::file_name_problem(name_);
    ImGui::Dummy({0.0F, 2.0F * unit});
    ImGui::BeginDisabled(wrong.has_value());
    if ((ui::text_button(icon::add, "Create project", nullptr, true, 180.0F * unit) || entered) &&
        !wrong) {
        choice =
            Choice{Choice::Kind::Create, path_from_utf8(location_) / path_from_utf8(name_), name_};
    }
    ImGui::EndDisabled();
    if (wrong) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", wrong->c_str());
    }
    ImGui::EndChild();

    ImGui::Dummy({0.0F, 14.0F * unit});
    title("Recent projects");
    ImGui::SameLine(width - 110.0F * unit);
    if (ui::text_button(icon::folder_open, "Open...", "Open a project that is not in this list",
                        false, 110.0F * unit)) {
        browser_.show(FileBrowser::Mode::Project,
                      settings.recent_projects.empty()
                          ? documents_folder()
                          : settings.recent_projects.front().parent_path());
    }
    const float footer = ImGui::GetFrameHeight() + 4.0F * unit +
                         ImGui::GetStyle().ItemSpacing.y * 2.0F + 2.0F * unit;
    ImGui::BeginChild("recent", {0.0F, -footer});
    if (settings.recent_projects.empty()) {
        ui::empty_note(icon::folder, "Projects that you open appear here");
    }
    std::optional<fs::path> forget;
    const float height = 54.0F * unit;
    for (const fs::path& folder : settings.recent_projects) {
        ImGui::PushID(display_path(folder).c_str());
        const ImVec2 low = ImGui::GetCursorScreenPos();
        const float space = ImGui::GetContentRegionAvail().x;
        ImDrawList& rows = *ImGui::GetWindowDrawList();
        rows.AddRectFilled(low, {low.x + space, low.y + height}, ui::packed(ui::colour::card),
                           8.0F * unit);
        if (ImGui::Selectable("##open", false, 0, {0.0F, height})) {
            choice = Choice{Choice::Kind::Open, folder, {}};
        }
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Remove from this list")) {
                forget = folder;
            }
            ImGui::EndPopup();
        }
        const ImVec2 tile{low.x + 10.0F * unit, low.y + 9.0F * unit};
        const float edge = 36.0F * unit;
        rows.AddRectFilled(tile, {tile.x + edge, tile.y + edge},
                           ui::packed(ui::faded(ui::colour::accent, 0.18F)), 8.0F * unit);
        const float symbol = ImGui::GetFontSize() * 1.25F;
        rows.AddText(ImGui::GetFont(), symbol,
                     {tile.x + (edge - symbol) * 0.5F, tile.y + (edge - symbol) * 0.5F},
                     ui::packed(ui::colour::accent), icon::cube);
        const std::string age = age_of(folder);
        const float age_width = ImGui::CalcTextSize(age.c_str()).x;
        const float text = low.x + 58.0F * unit;
        rows.AddText({low.x + space - age_width - 14.0F * unit, low.y + 18.0F * unit},
                     ui::packed(ui::colour::quiet), age.c_str());
        const float room = space - 58.0F * unit - age_width - 28.0F * unit;
        rows.AddText(ui::bold(), ImGui::GetFontSize(), {text, low.y + 9.0F * unit},
                     ui::packed(ui::colour::text), display_path(folder.filename()).c_str());
        ui::fitted_text(rows, {text, low.y + 28.0F * unit}, room, ui::packed(ui::colour::quiet),
                        display_path(folder.parent_path()).c_str());
        ImGui::PopID();
    }
    if (forget) {
        settings.remove_recent(*forget);
        settings_changed = true;
    }
    ImGui::EndChild();
    ImGui::Dummy({0.0F, 4.0F * unit});
    if (ImGui::Button("Continue without a project")) {
        choice = Choice{Choice::Kind::WithoutProject, {}, {}};
    }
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
