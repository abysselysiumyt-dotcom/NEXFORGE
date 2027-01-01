// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "panels/effects_panel.hpp"
#include "panels/materials_panel.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <system_error>

namespace nf::editor {

namespace fs = std::filesystem;

void FilesPanel::scan(const project::Project& project) {
    std::error_code error;
    if (root_ != project.folder() || !fs::is_directory(folder_, error)) {
        root_ = project.folder(); // Another project, or the folder is gone.
        folder_ = root_;
    }
    items_.clear();
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        Item item;
        item.path = it->path();
        item.name = display_path(item.path.filename());
        if (item.name.starts_with('.') || item.path.extension() == ".nfasset") {
            continue;
        }
        item.is_folder = it->is_directory(ignored);
        item.is_scene = !item.is_folder && item.path.extension() == ".nfscene";
        item.is_model = !item.is_folder && project::is_model_file(item.path);
        item.is_effect = !item.is_folder && item.path.extension() == scene::effect_file_extension;
        item.is_picture = !item.is_folder && project::is_picture_file(item.path);
        item.is_material = !item.is_folder && project::is_material_file(item.path);
        item.version = item.is_effect || item.is_material ? version_of(item.path) : 0;
        item.inner_path = project.inner_path(item.path).value_or("");
        items_.push_back(std::move(item));
    }
    std::ranges::sort(items_, [](const Item& a, const Item& b) {
        return a.is_folder != b.is_folder ? a.is_folder : a.name < b.name;
    });
}

/// The folders above this one, each as a button that leads there.
void FilesPanel::draw_path(const project::Project& project) {
    std::vector<fs::path> folders;
    for (fs::path folder = folder_;; folder = folder.parent_path()) {
        folders.push_back(folder);
        if (folder == root_ || folder == folder.parent_path()) {
            break;
        }
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.0F, 0.0F, 0.0F, 0.0F});
    std::optional<fs::path> enter;
    for (std::size_t i = folders.size(); i-- > 0;) {
        ImGui::PushID(static_cast<int>(i));
        const std::string name = folders[i] == root_
                                     ? std::string(icon::home) + "  " + project.name()
                                     : display_path(folders[i].filename());
        ImGui::PushStyleColor(ImGuiCol_Text, i == 0 ? ui::colour::text : ui::colour::quiet);
        if (ImGui::Button(name.c_str())) {
            enter = folders[i];
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
        ImGui::SameLine(0.0F, 0.0F);
        if (i > 0) {
            ImGui::TextDisabled("%s", icon::right);
            ImGui::SameLine(0.0F, 0.0F);
        }
    }
    ImGui::PopStyleColor();
    if (enter) {
        show(*enter);
    }
}

bool FilesPanel::draw_tile(const Item& item, bool is_start, float width, EffectPreviews& previews,
                           project::AssetLibrary* library) {
    const char* symbol = item.is_folder    ? icon::folder
                         : item.is_scene   ? icon::scene
                         : item.is_model   ? icon::model
                         : item.is_picture ? icon::image
                                           : icon::file;
    const ImVec4 tint = item.is_folder                     ? ImVec4{0.98F, 0.76F, 0.42F, 1.0F}
                        : item.is_scene                    ? ui::colour::accent
                        : item.is_model || item.is_picture ? ImVec4{0.48F, 0.72F, 1.0F, 1.0F}
                                                           : ui::faded(ui::colour::quiet, 0.6F);
    const float line = ImGui::GetTextLineHeight();
    const float big = line * 2.0F;
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const ImVec2 size{width, big + line + ui::px(24.0F)};
    if (item.is_effect) {
        ImGui::InvisibleButton("tile", size);
        draw_effect_tile(previews, {std::nullopt, item.path}, item.version, size, false);
        return ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    }
    if (item.is_material && library != nullptr) {
        ImGui::InvisibleButton("tile", size);
        draw_material_tile(previews, *library, item.path, item.version, size);
        return ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    }
    ImGui::Selectable("##tile", false, ImGuiSelectableFlags_AllowDoubleClick, size);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddText(ImGui::GetFont(), big, {low.x + (width - big) * 0.5F, low.y + ui::px(6.0F)},
                 ui::packed(tint), symbol);
    if (is_start) {
        list.AddText({low.x + width - ui::px(22.0F), low.y + ui::px(6.0F)},
                     ui::packed(ui::colour::play), icon::flag);
    }
    const float text = std::min(ImGui::CalcTextSize(item.name.c_str()).x, width - ui::px(8.0F));
    ui::fitted_text(list, {low.x + (width - text) * 0.5F, low.y + big + ui::px(14.0F)},
                    width - ui::px(8.0F),
                    ui::packed(item.is_folder || item.is_scene || item.is_model || item.is_picture
                                   ? ui::colour::text
                                   : ui::colour::quiet),
                    item.name.c_str());
    return ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
}

std::optional<FilesPanel::Request> FilesPanel::draw(const project::Project* project,
                                                    EffectPreviews& previews,
                                                    project::AssetLibrary* library) {
    std::optional<Request> request;
    if (ImGui::Begin("Project")) {
        if (project == nullptr) {
            ui::empty_note(icon::folder, "No project is open. See File > Projects.");
            ImGui::End();
            return request;
        }
        // Files also change outside of Studio. Looking once per second is cheap.
        seconds_until_scan_ -= ImGui::GetIO().DeltaTime;
        if (seconds_until_scan_ <= 0.0F || root_ != project->folder()) {
            scan(*project);
            seconds_until_scan_ = 1.0F;
        }

        draw_path(*project);
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float buttons = ui::px(28.0F) * 2.0F + ui::px(104.0F) + spacing * 3.0F;
        const float search = ui::px(170.0F);
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + spacing,
                                 ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x -
                                     buttons - search));
        ui::search_field("##search", search_, "Search here", search);
        for (const bool scene : {false, true}) {
            ImGui::SameLine();
            if (ui::icon_button({.icon = scene ? icon::scene_new : icon::folder_new,
                                 .id = scene ? "New scene" : "New folder",
                                 .help = scene ? "New scene" : "New folder"})) {
                new_is_scene_ = scene;
                open_new_dialog_ = true;
                new_name_.clear();
                problem_.clear();
            }
        }
        ImGui::SameLine();
        if (ui::text_button(
                icon::import, "Import",
                "Copies a model (GLB, glTF) or, in the tab Materials, a picture into the project",
                false, ui::px(104.0F))) {
            request = Request{Request::Kind::ImportModel, {}};
        }

        std::optional<fs::path> enter;
        if (ImGui::BeginChild("list")) {
            const float gap = ui::px(6.0F);
            const float space = ImGui::GetContentRegionAvail().x;
            const float columns =
                std::max(std::floor((space + gap) / (ui::px(108.0F) + gap)), 1.0F);
            const float width = std::floor((space + gap) / columns) - gap;
            int column = 0;
            int shown = 0;
            for (const Item& item : items_) {
                if (!search_.empty() && item.name.find(search_) == std::string::npos) {
                    continue;
                }
                if (column > 0) {
                    ImGui::SameLine(0.0F, gap);
                }
                column = (column + 1) % static_cast<int>(columns);
                ImGui::PushID(shown++);
                const bool start = item.is_scene && item.inner_path == project->start_scene();
                const bool twice = draw_tile(item, start, width, previews, library);
                if (item.is_model && ImGui::BeginDragDropSource()) {
                    const std::string text = display_path(item.path);
                    ImGui::SetDragDropPayload(model_payload, text.data(), text.size());
                    ImGui::Text("%s  %s", icon::model, item.name.c_str());
                    ImGui::EndDragDropSource();
                } else if (item.is_picture && ImGui::BeginDragDropSource()) {
                    const std::string text = display_path(item.path);
                    ImGui::SetDragDropPayload(picture_payload, text.data(), text.size());
                    ImGui::Text("%s  %s", icon::image, item.name.c_str());
                    ImGui::EndDragDropSource();
                } else if (!item.is_effect && !item.is_material) { // Those have done it already.
                    ImGui::SetItemTooltip("%s%s", item.name.c_str(),
                                          start           ? "\nThe project begins with this scene"
                                          : item.is_model ? "\nDouble-click, or drag it into the "
                                                            "viewport"
                                                          : "");
                }
                if (twice && item.is_folder) {
                    enter = item.path;
                } else if (twice && item.is_scene) {
                    request = Request{Request::Kind::OpenScene, item.path};
                } else if (twice && item.is_model) {
                    request = Request{Request::Kind::AddModel, item.path};
                } else if (twice && item.is_effect) {
                    request = Request{Request::Kind::AddEffect, item.path};
                } else if (twice && item.is_material) {
                    request = Request{Request::Kind::OpenMaterial, item.path};
                }
                if (item.is_scene && ImGui::BeginPopupContextItem("scene menu")) {
                    if (ImGui::MenuItem("Open")) {
                        request = Request{Request::Kind::OpenScene, item.path};
                    }
                    if (ImGui::MenuItem("Use as start scene", nullptr, start,
                                        !start && !item.inner_path.empty())) {
                        request = Request{Request::Kind::SetStartScene, item.path};
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (shown == 0) {
                ui::empty_note(icon::folder_open, search_.empty() ? "This folder is empty"
                                                                  : "Nothing here has this name");
            }
        }
        ImGui::EndChild();
        if (enter) {
            show(*enter);
        }
        draw_new_dialog(*project);
    }
    ImGui::End();
    return request;
}

void FilesPanel::draw_new_dialog(const project::Project& project) {
    constexpr const char* title = "New###new file";
    if (std::exchange(open_new_dialog_, false)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    ImGui::TextUnformatted(new_is_scene_ ? "Name of the new scene" : "Name of the new folder");
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22.0F);
    bool create = ImGui::InputText("##name", &new_name_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::TextUnformatted(problem_.c_str());
    create |= ImGui::Button("Create");
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    } else if (create) {
        const std::string name =
            new_name_ + (new_is_scene_ && !new_name_.ends_with(".nfscene") ? ".nfscene" : "");
        std::error_code error;
        const fs::path path = folder_ / path_from_utf8(name);
        if (const auto wrong = project::file_name_problem(new_name_.empty() ? "" : name)) {
            problem_ = *wrong;
        } else if (fs::exists(path, error)) {
            problem_ = "This name is already used";
        } else {
            Status status;
            if (new_is_scene_) {
                status = Document().save(path);
            } else if (!fs::create_directory(path, error)) {
                status = make_error(ErrorCode::Io, "Cannot create '{}'", display_path(path));
            }
            if (status) {
                ImGui::CloseCurrentPopup();
                scan(project);
            } else {
                problem_ = status.error().message;
            }
        }
    }
    ImGui::EndPopup();
}

} // namespace nf::editor
