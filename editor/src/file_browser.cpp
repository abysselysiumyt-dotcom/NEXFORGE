// SPDX-License-Identifier: Apache-2.0
#include "file_browser.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/platform/system.hpp"
#include "nexforge/project/asset_library.hpp"

#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <system_error>
#include <utility>

namespace nf::editor {
namespace {

const char* extension_for(FileBrowser::Mode mode) {
    return mode == FileBrowser::Mode::Project ? ".nexforge" : ".nfscene";
}

const char* title_for(FileBrowser::Mode mode) {
    switch (mode) {
    case FileBrowser::Mode::Open:
        return "Open scene";
    case FileBrowser::Mode::Save:
        return "Save scene as";
    case FileBrowser::Mode::Project:
        return "Open project";
    case FileBrowser::Mode::Folder:
        return "Choose a folder";
    case FileBrowser::Mode::Model:
        return "Import a model (.glb or .gltf)";
    case FileBrowser::Mode::Picture:
        return "Import a picture (.png or .jpg)";
    }
    return "";
}

bool can_choose(FileBrowser::Mode mode, const std::filesystem::path& file) {
    return mode == FileBrowser::Mode::Model     ? project::is_model_file(file)
           : mode == FileBrowser::Mode::Picture ? project::is_picture_file(file)
                                                : file.extension() == extension_for(mode);
}

} // namespace

void FileBrowser::show(Mode mode, const std::filesystem::path& suggestion) {
    mode_ = mode;
    visible_ = true;
    open_popup_ = true;
    ask_replace_ = false;
    std::error_code error;
    if (std::filesystem::is_directory(suggestion, error)) {
        name_ = mode == Mode::Save ? "Untitled.nfscene" : "";
        enter(suggestion);
    } else {
        name_ = display_path(suggestion.filename());
        enter(suggestion.parent_path());
    }
}

void FileBrowser::close() {
    visible_ = false;
    ImGui::CloseCurrentPopup();
}

void FileBrowser::enter(const std::filesystem::path& folder) {
    ask_replace_ = false;
    std::error_code error;
    std::vector<Item> items;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        const bool is_folder = it->is_directory(ignored);
        std::string name = display_path(it->path().filename());
        if (!name.starts_with('.') &&
            (is_folder || (mode_ != Mode::Folder && can_choose(mode_, it->path())))) {
            items.push_back({it->path(), std::move(name), is_folder});
        }
    }
    if (error) {
        problem_ = "This folder cannot be opened";
        folder_text_ = display_path(folder_);
        return;
    }
    std::ranges::sort(items, [](const Item& a, const Item& b) {
        return a.is_folder != b.is_folder ? a.is_folder : a.name < b.name;
    });
    items_ = std::move(items);
    problem_.clear();
    folder_ = folder;
    folder_text_ = display_path(folder);
}

std::optional<std::filesystem::path> FileBrowser::confirm() {
    if (mode_ == Mode::Folder) {
        return folder_;
    }
    if (name_.empty()) {
        problem_ = "Choose a file or type a name";
        return std::nullopt;
    }
    std::filesystem::path file = folder_ / path_from_utf8(name_);
    std::error_code error;
    if (std::filesystem::is_directory(file, error)) {
        name_.clear();
        enter(file);
        return std::nullopt;
    }
    if ((mode_ == Mode::Model || mode_ == Mode::Picture) && !can_choose(mode_, file)) {
        for (const char* extension : {".glb", ".gltf", ".png", ".jpg", ".jpeg"}) {
            std::filesystem::path complete = file;
            complete += extension;
            if (std::filesystem::exists(complete, error)) {
                file = complete;
                break;
            }
        }
    } else if (!can_choose(mode_, file)) {
        file += extension_for(mode_);
    }
    const bool exists = std::filesystem::exists(file, error);
    if (mode_ != Mode::Save && !exists) {
        problem_ = "This file does not exist";
        return std::nullopt;
    }
    if (!can_choose(mode_, file)) {
        problem_ = mode_ == Mode::Picture ? "Pictures have to be PNG or JPEG files"
                                          : "Models have to be GLB or glTF files";
        return std::nullopt;
    }
    if (mode_ == Mode::Save && exists && !ask_replace_) {
        ask_replace_ = true;
        focus_action_ = true;
        return std::nullopt;
    }
    return file;
}

std::optional<std::filesystem::path> FileBrowser::draw() {
    if (!visible_) {
        return std::nullopt;
    }
    const char* title = title_for(mode_);
    if (open_popup_) {
        ImGui::OpenPopup(title);
        open_popup_ = false;
    }
    const float unit = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    ImGui::SetNextWindowSize({unit * 42.0F, unit * 28.0F}, ImGuiCond_Appearing);
    bool keep_open = true;
    if (!ImGui::BeginPopupModal(title, &keep_open, ImGuiWindowFlags_NoSavedSettings)) {
        visible_ = false; // Closed with the X.
        return std::nullopt;
    }

    std::optional<std::filesystem::path> result;
    if (ui::icon_button({.icon = icon::up, .id = "Up", .help = "The folder above"})) {
        enter(folder_.parent_path());
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::home, .id = "Home", .help = "Your own folder"})) {
        if (const auto home = platform::home_directory()) {
            enter(home.value());
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0F);
    if (ImGui::InputText("##folder", &folder_text_, ImGuiInputTextFlags_EnterReturnsTrue)) {
        enter(path_from_utf8(folder_text_));
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0F +
                         ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    std::optional<std::filesystem::path> enter_folder;
    if (ImGui::BeginChild("files", {0.0F, -footer}, ImGuiChildFlags_Borders)) {
        for (const Item& item : items_) {
            const std::string label =
                std::string(item.is_folder ? icon::folder : icon::file) + "   " + item.name;
            if (ImGui::Selectable(label.c_str(), !item.is_folder && item.name == name_,
                                  ImGuiSelectableFlags_AllowDoubleClick |
                                      ImGuiSelectableFlags_NoAutoClosePopups)) {
                const bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                if (item.is_folder) {
                    if (twice) {
                        enter_folder = item.path;
                    }
                } else {
                    name_ = item.name;
                    ask_replace_ = false;
                    if (twice) {
                        result = confirm();
                    }
                }
            }
        }
        if (items_.empty()) {
            ImGui::TextDisabled(mode_ == Mode::Folder    ? "No folders in here"
                                : mode_ == Mode::Project ? "No project in this folder"
                                : mode_ == Mode::Model   ? "No models in this folder"
                                : mode_ == Mode::Picture ? "No pictures in this folder"
                                                         : "No scenes in this folder");
        }
    }
    ImGui::EndChild();
    if (enter_folder) {
        enter(*enter_folder);
    }

    if (mode_ != Mode::Folder) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Name");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        if (ImGui::InputText("##name", &name_, ImGuiInputTextFlags_EnterReturnsTrue)) {
            result = confirm();
        }
        if (ImGui::IsItemEdited()) {
            ask_replace_ = false;
        }
    }

    if (ask_replace_) {
        ImGui::Text("%s already exists. Replace it?", name_.c_str());
    } else {
        ImGui::TextUnformatted(problem_.c_str());
    }
    const char* action = mode_ == Mode::Folder  ? "Choose"
                         : mode_ == Mode::Model ? "Import"
                         : mode_ != Mode::Save  ? "Open"
                         : ask_replace_         ? "Replace"
                                                : "Save";
    if (std::exchange(focus_action_, false)) {
        ImGui::SetKeyboardFocusHere();
    }
    if (ImGui::Button(action, {unit * 7.0F, 0.0F})) {
        result = confirm();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {unit * 7.0F, 0.0F}) || result ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        close();
    }
    ImGui::EndPopup();
    return result;
}

} // namespace nf::editor
