// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/file.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "panels/panels.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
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
        item.inner_path = project.inner_path(item.path).value_or("");
        items_.push_back(std::move(item));
    }
    std::ranges::sort(items_, [](const Item& a, const Item& b) {
        return a.is_folder != b.is_folder ? a.is_folder : a.name < b.name;
    });
}

std::optional<FilesPanel::Request> FilesPanel::draw(const project::Project* project) {
    std::optional<Request> request;
    if (ImGui::Begin("Files")) {
        if (project == nullptr) {
            ImGui::TextDisabled("No project is open. See File > Projects.");
        } else {
            // Files also change outside of Studio. Looking once per second is cheap.
            seconds_until_scan_ -= ImGui::GetIO().DeltaTime;
            if (seconds_until_scan_ <= 0.0F || root_ != project->folder()) {
                scan(*project);
                seconds_until_scan_ = 1.0F;
            }

            std::optional<fs::path> enter;
            ImGui::BeginDisabled(folder_ == root_);
            if (ImGui::Button("Up")) {
                enter = folder_.parent_path();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            for (const bool scene : {false, true}) {
                if (ImGui::Button(scene ? "New scene" : "New folder")) {
                    new_is_scene_ = scene;
                    open_new_dialog_ = true;
                    new_name_.clear();
                    problem_.clear();
                }
                ImGui::SameLine();
            }
            if (ImGui::Button("Import model...")) {
                request = Request{Request::Kind::ImportModel, {}};
            }
            ImGui::SetItemTooltip("Copies a GLB or glTF file into the project");
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            const std::string place = project->inner_path(folder_).value_or("");
            ImGui::TextDisabled("%s",
                                (project->name() + (place.empty() ? "" : " / " + place)).c_str());
            ImGui::Separator();

            if (ImGui::BeginChild("list")) {
                for (const Item& item : items_) {
                    const bool start = item.is_scene && item.inner_path == project->start_scene();
                    const std::string label = (item.is_folder ? "[ ] " : "      ") + item.name +
                                              (start ? "   (start scene)" : "");
                    ImGui::PushStyleColor(
                        ImGuiCol_Text,
                        ImGui::GetStyleColorVec4(item.is_folder || item.is_scene || item.is_model
                                                     ? ImGuiCol_Text
                                                     : ImGuiCol_TextDisabled));
                    ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
                    ImGui::PopStyleColor();
                    if (item.is_model) {
                        if (ImGui::BeginDragDropSource()) {
                            const std::string text = display_path(item.path);
                            ImGui::SetDragDropPayload(model_payload, text.data(), text.size());
                            ImGui::TextUnformatted(item.name.c_str());
                            ImGui::EndDragDropSource();
                        } else {
                            ImGui::SetItemTooltip("Double-click, or drag it into the viewport");
                        }
                    }
                    const bool twice = ImGui::IsItemHovered() &&
                                       ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                    if (twice && item.is_folder) {
                        enter = item.path;
                    } else if (twice && item.is_scene) {
                        request = Request{Request::Kind::OpenScene, item.path};
                    }
                    if (twice && item.is_model) {
                        request = Request{Request::Kind::AddModel, item.path};
                    }
                    if (item.is_scene && ImGui::BeginPopupContextItem()) {
                        if (ImGui::MenuItem("Open")) {
                            request = Request{Request::Kind::OpenScene, item.path};
                        }
                        if (ImGui::MenuItem("Use as start scene", nullptr, start,
                                            !start && !item.inner_path.empty())) {
                            request = Request{Request::Kind::SetStartScene, item.path};
                        }
                        ImGui::EndPopup();
                    }
                }
                if (items_.empty()) {
                    ImGui::TextDisabled("This folder is empty");
                }
            }
            ImGui::EndChild();
            if (enter) {
                folder_ = *enter;
                refresh();
            }
            draw_new_dialog(*project);
        }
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
