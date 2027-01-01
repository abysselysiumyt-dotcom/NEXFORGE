// SPDX-License-Identifier: Apache-2.0
#include "panels/files_panel.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/material/templates.hpp"
#include "nexforge/project/file_actions.hpp"
#include "nexforge/scene/scene_file.hpp"
#include "panels/effects_panel.hpp"
#include "panels/materials_panel.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <system_error>

namespace nf::editor {

namespace fs = std::filesystem;

namespace {

using Wanted = FilesPanel::Request::Kind;

std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string with_symbol(const char* symbol, std::string_view text) {
    return std::string(symbol) + "   " + std::string(text);
}

constexpr ImVec4 folder_colour{0.98F, 0.76F, 0.42F, 1.0F};
constexpr ImVec4 file_colour{0.48F, 0.72F, 1.0F, 1.0F};

} // namespace

FilesPanel::Folder FilesPanel::scan_folders(const fs::path& path, std::string name, int depth) {
    Folder folder{path, std::move(name), {}};
    constexpr int deepest = 12;
    std::error_code error;
    if (depth >= deepest) {
        return folder;
    }
    for (fs::directory_iterator it(path, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        std::string inner = display_path(it->path().filename());
        if (!inner.starts_with('.') && it->is_directory(ignored) && !it->is_symlink(ignored)) {
            folder.inside.push_back(scan_folders(it->path(), std::move(inner), depth + 1));
        }
    }
    std::ranges::sort(folder.inside, {}, &Folder::name);
    return folder;
}

void FilesPanel::scan(const project::Project& project) {
    std::error_code error;
    if (root_ != project.folder() || !fs::is_directory(folder_, error)) {
        root_ = project.folder(); // Another project, or the folder is gone.
        folder_ = root_;
        selected_.clear();
        renamed_.clear();
    }
    folders_ = scan_folders(root_, project.name(), 0);
    items_.clear();
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        Item item;
        item.path = it->path();
        item.name = display_path(item.path.filename());
        if (item.name.starts_with('.') || item.path.extension() == ".nfasset" ||
            item.path == root_ / project::project_file_name) {
            continue; // Nobody can do anything useful with these here.
        }
        item.kind = it->is_directory(ignored)              ? Kind::Folder
                    : item.path.extension() == ".nfscene"  ? Kind::Scene
                    : project::is_model_file(item.path)    ? Kind::Model
                    : project::is_effect_file(item.path)   ? Kind::Effect
                    : project::is_picture_file(item.path)  ? Kind::Picture
                    : project::is_material_file(item.path) ? Kind::Material
                                                           : Kind::Other;
        const bool ours =
            item.kind == Kind::Scene || item.kind == Kind::Effect || item.kind == Kind::Material;
        item.shown = ours ? display_path(item.path.stem()) : item.name;
        item.version =
            item.kind == Kind::Effect || item.kind == Kind::Material ? version_of(item.path) : 0;
        item.inner_path = project.inner_path(item.path).value_or("");
        items_.push_back(std::move(item));
    }
    std::ranges::sort(items_, [](const Item& a, const Item& b) {
        const bool first = a.kind == Kind::Folder;
        const bool second = b.kind == Kind::Folder;
        return first != second ? first : lower(a.name) < lower(b.name);
    });
    std::erase_if(selected_, [this](const fs::path& path) {
        return std::ranges::find(items_, path, &Item::path) == items_.end();
    });
}

void FilesPanel::show(const fs::path& folder) {
    folder_ = folder;
    search_.clear();
    selected_.clear();
    renamed_.clear();
    refresh();
}

void FilesPanel::begin_naming(const fs::path& file) {
    if (folder_ != file.parent_path()) {
        show(file.parent_path());
    }
    search_.clear();
    selected_ = {file};
    renamed_ = file;
    rename_starts_ = true;
    std::error_code error;
    new_name_ = display_path(fs::is_directory(file, error) ? file.filename() : file.stem());
    refresh();
}

void FilesPanel::select(const std::vector<fs::path>& files) {
    selected_ = {files.begin(), files.end()};
    refresh();
}

void FilesPanel::accept_files(const fs::path& folder) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    for (const char* type :
         {file_payload, model_payload, picture_payload, material_payload, effect_payload}) {
        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(type);
        if (payload == nullptr) {
            continue;
        }
        const std::string_view text(static_cast<const char*>(payload->Data),
                                    static_cast<std::size_t>(payload->DataSize));
        fs::path file;
        if (type != effect_payload) {
            file = path_from_utf8(text);
        } else if (const auto source = EffectSource::from_key(text)) {
            file = source->file; // Empty for a template, which is not a file.
        }
        if (!file.empty()) {
            // Whoever drags one of several selected ones means all of them.
            request_ = Request{Wanted::Move,
                               selected_.contains(file) ? selected() : std::vector{file}, folder};
        }
    }
    ImGui::EndDragDropTarget();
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
    for (std::size_t i = folders.size(); i-- > 0;) {
        ImGui::PushID(static_cast<int>(i));
        const std::string name = folders[i] == root_
                                     ? std::string(icon::home) + "  " + project.name()
                                     : display_path(folders[i].filename());
        ImGui::PushStyleColor(ImGuiCol_Text, i == 0 ? ui::colour::text : ui::colour::quiet);
        if (ImGui::Button(name.c_str())) {
            enter_ = folders[i];
        }
        ImGui::PopStyleColor();
        accept_files(folders[i]);
        ImGui::PopID();
        ImGui::SameLine(0.0F, 0.0F);
        if (i > 0) {
            ImGui::TextDisabled("%s", icon::right);
            ImGui::SameLine(0.0F, 0.0F);
        }
    }
    ImGui::PopStyleColor();
}

void FilesPanel::draw_tree(const Folder& folder, bool is_root) {
    ImGui::PushID(display_path(folder.path).c_str());
    const bool inside = project::is_within(folder_, folder.path);
    if (inside && folder_ != folder.path) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Appearing);
    }
    const ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
        (folder.inside.empty() ? ImGuiTreeNodeFlags_Leaf : ImGuiTreeNodeFlags_None) |
        (is_root ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None) |
        (folder_ == folder.path ? ImGuiTreeNodeFlags_Selected : ImGuiTreeNodeFlags_None);
    const bool opened =
        ImGui::TreeNodeEx("folder", flags, "%s", with_symbol(icon::folder, folder.name).c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        enter_ = folder.path;
    }
    accept_files(folder.path);
    if (opened) {
        for (const Folder& inner : folder.inside) {
            draw_tree(inner, false);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void FilesPanel::draw_new_items() {
    if (ImGui::MenuItem(with_symbol(icon::folder_new, "Folder").c_str())) {
        request_ = Request{Wanted::NewFolder};
    }
    ImGui::Separator();
    if (ImGui::MenuItem(with_symbol(icon::material, "Material").c_str())) {
        request_ = Request{Wanted::NewMaterial};
    }
    if (ImGui::MenuItem(with_symbol(icon::fire, "Nex effect").c_str())) {
        request_ = Request{Wanted::NewEffect};
    }
    if (ImGui::MenuItem(with_symbol(icon::scene_new, "Scene").c_str())) {
        request_ = Request{Wanted::NewScene};
    }
    ImGui::Separator();
    if (ImGui::BeginMenu(with_symbol(icon::material, "Material from a template").c_str())) {
        const auto all = material::templates();
        for (std::size_t i = 1; i < all.size(); ++i) { // The first one is plain.
            if (ImGui::MenuItem(std::string(all[i].name).c_str())) {
                request_ = Request{.kind = Wanted::NewMaterial, .number = i};
            }
            ImGui::SetItemTooltip("%s", std::string(all[i].help).c_str());
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(with_symbol(icon::fire, "Nex effect from a template").c_str())) {
        for (const scene::Effect effect : scene::all_effects) {
            if (ImGui::MenuItem(scene::name_of(effect))) {
                request_ = Request{.kind = Wanted::NewEffect, .effect = effect};
            }
        }
        ImGui::EndMenu();
    }
}

void FilesPanel::open(const Item& item) {
    switch (item.kind) {
    case Kind::Folder:
        enter_ = item.path;
        break;
    case Kind::Scene:
        request_ = Request{Wanted::OpenScene, {item.path}};
        break;
    case Kind::Model:
        request_ = Request{Wanted::AddModel, {item.path}};
        break;
    case Kind::Effect:
        request_ = Request{Wanted::OpenEffect, {item.path}};
        break;
    case Kind::Material:
        request_ = Request{Wanted::OpenMaterial, {item.path}};
        break;
    case Kind::Picture:
    case Kind::Other:
        break;
    }
}

void FilesPanel::draw_item_menu(const Item& item, bool is_start) {
    if (!ImGui::BeginPopupContextItem("item menu")) {
        return;
    }
    if (!selected_.contains(item.path)) {
        selected_ = {item.path};
    }
    const bool one = selected_.size() == 1;
    if (!one) {
        ImGui::TextDisabled("%d selected", static_cast<int>(selected_.size()));
    }
    if (one && item.kind != Kind::Picture && item.kind != Kind::Other) {
        if (ImGui::MenuItem(with_symbol(item.kind == Kind::Model ? icon::add : icon::folder_open,
                                        item.kind == Kind::Model ? "Add to the scene" : "Open")
                                .c_str())) {
            open(item);
        }
    }
    if (one && item.kind == Kind::Effect &&
        ImGui::MenuItem(with_symbol(icon::add, "Add to the scene").c_str())) {
        request_ = Request{Wanted::AddEffect, {item.path}};
    }
    if (one && item.kind == Kind::Scene &&
        ImGui::MenuItem(with_symbol(icon::flag, "Use as start scene").c_str(), nullptr, is_start,
                        !is_start && !item.inner_path.empty())) {
        request_ = Request{Wanted::SetStartScene, {item.path}};
    }
    ImGui::Separator();
    if (ImGui::MenuItem(with_symbol(icon::rename, "Rename").c_str(), "F2", false, one)) {
        begin_naming(item.path);
    }
    if (ImGui::MenuItem(with_symbol(icon::copy, "Duplicate").c_str(), "Ctrl+D")) {
        request_ = Request{Wanted::Duplicate, selected()};
    }
    if (ImGui::MenuItem(with_symbol(icon::remove, "Delete...").c_str(), "Del")) {
        ask_to_delete();
    }
    ImGui::EndPopup();
}

void FilesPanel::ask_to_delete() {
    to_delete_ = selected();
    open_delete_ = true;
}

void FilesPanel::look_for_users(const scene::Scene& open_scene) {
    users_ = project::users_of(root_, to_delete_);
    const auto text = scene::scene_to_text(open_scene);
    used_in_open_scene_ =
        text && project::mentions(text.value(), project::ids_of(root_, to_delete_));
}

void FilesPanel::draw_name_field(const Item& item, ImVec2 low, float width) {
    ImGui::SetCursorScreenPos(low);
    ImGui::SetNextItemWidth(width);
    const bool starts = std::exchange(rename_starts_, false);
    if (starts) {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetScrollHereY();
    }
    const bool enter =
        ImGui::InputText("##rename", &new_name_,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const bool left = ImGui::IsItemDeactivated();
    const std::string name =
        new_name_ + (item.kind == Kind::Folder ? "" : display_path(item.path.extension()));
    const auto problem = project::file_name_problem(new_name_.empty() ? "" : name);
    if (problem && !left) {
        ImGui::SetTooltip("%s", problem->c_str());
    }
    if (!enter && !left) {
        return;
    }
    renamed_.clear();
    if (!problem && name != item.name && !ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        request_ =
            Request{Wanted::Rename, {item.path}, item.path.parent_path() / path_from_utf8(name)};
    }
}

void FilesPanel::draw_tile(const Item& item, bool is_start, ImVec2 size, EffectPreviews& previews,
                           project::AssetLibrary* library) {
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const float line = ImGui::GetTextLineHeight();
    const bool named = renamed_ == item.path;
    ImGui::SetNextItemAllowOverlap();
    // On release, since pressing the button may begin to drag several selected ones.
    if (ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav)) {
        if (!ImGui::GetIO().KeyCtrl) {
            selected_ = {item.path};
        } else if (!selected_.erase(item.path)) {
            selected_.insert(item.path);
        }
    }
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && !named && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        open(item);
    }
    ImDrawList& list = *ImGui::GetWindowDrawList();
    if (item.kind == Kind::Effect) {
        draw_effect_tile(previews, {std::nullopt, item.path}, item.version, size, true);
    } else if (item.kind == Kind::Material && library != nullptr) {
        draw_material_tile(previews, *library, item.path, item.version, size);
    } else {
        const char* symbol = item.kind == Kind::Folder    ? icon::folder
                             : item.kind == Kind::Scene   ? icon::scene
                             : item.kind == Kind::Model   ? icon::model
                             : item.kind == Kind::Picture ? icon::image
                                                          : icon::file;
        const ImVec4 tint = item.kind == Kind::Folder  ? folder_colour
                            : item.kind == Kind::Scene ? ui::colour::accent
                            : item.kind == Kind::Model || item.kind == Kind::Picture
                                ? file_colour
                                : ui::faded(ui::colour::quiet, 0.6F);
        if (ImGui::BeginDragDropSource()) {
            const std::string text = display_path(item.path);
            ImGui::SetDragDropPayload(item.kind == Kind::Model     ? model_payload
                                      : item.kind == Kind::Picture ? picture_payload
                                                                   : file_payload,
                                      text.data(), text.size());
            ImGui::Text("%s  %s", symbol, item.shown.c_str());
            ImGui::EndDragDropSource();
        } else {
            ImGui::SetItemTooltip("%s%s", item.name.c_str(),
                                  is_start ? "\nThe project begins with this scene"
                                  : item.kind == Kind::Model
                                      ? "\nDouble click, or drag it into the "
                                        "viewport"
                                      : "");
        }
        list.AddRectFilled(
            low, {low.x + size.x, low.y + size.y},
            ui::packed(hovered ? ui::colour::hover : ui::faded(ui::colour::card, 0.55F)),
            ui::px(8.0F));
        const float big = line * 2.2F;
        const float space = size.y - line - ui::px(8.0F);
        list.AddText(ImGui::GetFont(), big,
                     {low.x + (size.x - big) * 0.5F, low.y + (space - big) * 0.5F + ui::px(2.0F)},
                     ui::packed(tint), symbol);
        if (is_start) {
            list.AddText({low.x + size.x - ui::px(22.0F), low.y + ui::px(6.0F)},
                         ui::packed(ui::colour::play), icon::flag);
        }
        if (!named) {
            const float text =
                std::min(ImGui::CalcTextSize(item.shown.c_str()).x, size.x - ui::px(8.0F));
            ui::fitted_text(
                list, {low.x + (size.x - text) * 0.5F, low.y + size.y - line - ui::px(5.0F)},
                size.x - ui::px(8.0F),
                ui::packed(item.kind == Kind::Other ? ui::colour::quiet : ui::colour::text),
                item.shown.c_str());
        }
    }
    if (item.kind == Kind::Folder) {
        accept_files(item.path);
    }
    if (selected_.contains(item.path)) {
        list.AddRect(low, {low.x + size.x, low.y + size.y}, ui::packed(ui::colour::accent),
                     ui::px(8.0F), ui::px(2.0F));
    }
    draw_item_menu(item, is_start);
    if (named) {
        const float height = ImGui::GetFrameHeight();
        draw_name_field(item, {low.x + ui::px(2.0F), low.y + size.y - height}, size.x - ui::px(4));
        ImGui::SetCursorScreenPos(low);
        ImGui::Dummy(size);
    }
}

void FilesPanel::use_keys() {
    focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!focused_ || selected_.empty() || ImGui::GetIO().WantTextInput ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        ask_to_delete();
    } else if (ImGui::IsKeyPressed(ImGuiKey_F2, false) && selected_.size() == 1) {
        begin_naming(*selected_.begin());
    } else if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        request_ = Request{Wanted::Duplicate, selected()};
    }
}

std::optional<FilesPanel::Request> FilesPanel::draw(const project::Project* project,
                                                    const scene::Scene& open_scene,
                                                    EffectPreviews& previews,
                                                    project::AssetLibrary* library) {
    request_.reset();
    enter_.reset();
    if (!ImGui::Begin("Project")) {
        focused_ = false;
        ImGui::End();
        return std::nullopt;
    }
    if (project == nullptr) {
        focused_ = false;
        ui::empty_note(icon::folder, "No project is open. See File > Projects.");
        ImGui::End();
        return std::nullopt;
    }
    use_keys();
    // Files also change outside of Studio. Looking once per second is cheap.
    seconds_until_scan_ -= ImGui::GetIO().DeltaTime;
    if (seconds_until_scan_ <= 0.0F || root_ != project->folder()) {
        scan(*project);
        seconds_until_scan_ = 1.0F;
    }

    if (ui::text_button(icon::add, "New", "A folder, material, effect or scene in this folder",
                        true)) {
        ImGui::OpenPopup("new menu");
    }
    if (ImGui::BeginPopup("new menu")) {
        draw_new_items();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ui::text_button(icon::import, "Import",
                        "Copies a model (GLB, glTF) or, in the tab Materials, a picture into the "
                        "project")) {
        request_ = Request{Wanted::Import};
    }
    ImGui::SameLine();
    draw_path(*project);
    const float search = ui::px(170.0F);
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + ImGui::GetStyle().ItemSpacing.x,
                             ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - search));
    ui::search_field("##search", search_, "Search here", search);

    // With enough space, all folders are beside the files.
    if (ImGui::GetContentRegionAvail().x > ui::px(720.0F)) {
        if (ImGui::BeginChild("folders", {ui::px(180.0F), 0.0F})) {
            ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, ui::px(14.0F));
            draw_tree(folders_, true);
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::SameLine();
    }
    if (ImGui::BeginChild("list")) {
        const float gap = ui::px(6.0F);
        const float space = ImGui::GetContentRegionAvail().x;
        const float columns = std::max(std::floor((space + gap) / (ui::px(108.0F) + gap)), 1.0F);
        const ImVec2 size{std::floor((space + gap) / columns) - gap, ui::px(92.0F)};
        const std::string wanted = lower(search_);
        int column = 0;
        int shown = 0;
        for (const Item& item : items_) {
            if (lower(item.name).find(wanted) == std::string::npos) {
                continue;
            }
            if (column > 0) {
                ImGui::SameLine(0.0F, gap);
            }
            column = (column + 1) % static_cast<int>(columns);
            ImGui::PushID(item.name.c_str());
            draw_tile(item, item.kind == Kind::Scene && item.inner_path == project->start_scene(),
                      size, previews, library);
            ImGui::PopID();
            ++shown;
        }
        if (shown == 0) {
            ui::empty_note(icon::folder_open,
                           search_.empty() ? "This folder is empty. Right click to make something"
                                           : "Nothing here has this name");
        }
        if (ImGui::BeginPopupContextWindow("new here", ImGuiPopupFlags_MouseButtonRight |
                                                           ImGuiPopupFlags_NoOpenOverItems)) {
            ImGui::TextDisabled("New");
            draw_new_items();
            ImGui::Separator();
            if (ImGui::MenuItem(with_symbol(icon::import, "Import...").c_str())) {
                request_ = Request{Wanted::Import};
            }
            ImGui::EndPopup();
        }
        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            selected_.clear();
        }
    }
    ImGui::EndChild();
    if (enter_) {
        show(*enter_);
    }
    if (open_delete_) {
        look_for_users(open_scene);
    }
    draw_delete_dialog(*project);
    ImGui::End();
    return std::exchange(request_, std::nullopt);
}

void FilesPanel::draw_delete_dialog(const project::Project& project) {
    constexpr const char* title = "Delete###delete files";
    if (std::exchange(open_delete_, false) && !to_delete_.empty()) {
        ImGui::OpenPopup(title);
    }
    if (to_delete_.empty()) {
        return;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        to_delete_.clear();
        return;
    }
    if (to_delete_.size() == 1) {
        ImGui::Text("Delete \"%s\"?", display_path(to_delete_[0].filename()).c_str());
    } else {
        ImGui::Text("Delete these %d files and folders?", static_cast<int>(to_delete_.size()));
    }
    if (!users_.empty() || used_in_open_scene_) {
        ImGui::Spacing();
        ImGui::TextColored(ui::colour::warning, "%s  Still used by:", icon::warning);
        if (used_in_open_scene_) {
            ImGui::BulletText("the scene that is open");
        }
        constexpr std::size_t most = 6;
        for (std::size_t i = 0; i < std::min(users_.size(), most); ++i) {
            ImGui::BulletText(
                "%s",
                project.inner_path(users_[i]).value_or(display_path(users_[i].filename())).c_str());
        }
        if (users_.size() > most) {
            ImGui::BulletText("and %d more", static_cast<int>(users_.size() - most));
        }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("It goes into the hidden folder \".trash\" of the project.");
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetNavCursorVisible(true);
    }
    if (ImGui::Button("Delete")) {
        request_ = Request{Wanted::Delete, to_delete_};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace nf::editor
