// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "effect_previews.hpp"
#include "nexforge/project/asset_library.hpp"
#include "nexforge/project/project.hpp"
#include "nexforge/scene/effects.hpp"

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace nf::editor {

/// Drags files and folders of the project that have no kind of drag of their own, given as UTF-8
/// text.
inline constexpr const char* file_payload = "NEXFORGE_FILE";

/// The files of the project: to make, open, name, sort, copy and delete them.
///
/// The panel only says what should happen. Studio does it, since open files may be concerned.
class FilesPanel {
  public:
    struct Request {
        enum class Kind {
            OpenScene,
            SetStartScene,
            AddModel,
            AddEffect,
            OpenEffect,
            OpenMaterial,
            Import,      ///< Into the folder that is shown.
            NewFolder,   ///< As the ones below: in the folder that is shown.
            NewScene,    //
            NewMaterial, ///< From the template with `number`.
            NewEffect,   ///< From `effect`, or plain without one.
            Rename,      ///< The file gets the path `target`.
            Move,        ///< The files go into the folder `target`.
            Duplicate,
            Delete
        } kind;
        std::vector<std::filesystem::path> files = {};
        std::filesystem::path target = {};
        std::size_t number = 0;
        std::optional<scene::Effect> effect = {};
    };

    /// `project` is null when none is open. `open_scene` may have changes that are not in its file
    /// yet, which count when something is deleted.
    [[nodiscard]] std::optional<Request> draw(const project::Project* project,
                                              const scene::Scene& open_scene,
                                              EffectPreviews& previews,
                                              project::AssetLibrary* library);
    /// Shows new files right away instead of within a second.
    void refresh() { seconds_until_scan_ = 0.0F; }
    /// Goes to a folder of the project.
    void show(const std::filesystem::path& folder);
    /// Selects something new and lets the user name it.
    void begin_naming(const std::filesystem::path& file);
    void select(const std::vector<std::filesystem::path>& files);
    [[nodiscard]] const std::filesystem::path& folder() const { return folder_; }
    /// Whether keys such as Delete are meant for files.
    [[nodiscard]] bool focused() const { return focused_; }
    void hide() { focused_ = false; }

  private:
    enum class Kind { Folder, Scene, Model, Effect, Picture, Material, Other };
    struct Item {
        Kind kind = Kind::Other;
        std::filesystem::path path;
        std::string name;          ///< With its extension.
        std::string shown;         ///< Without the one of our own files, whose picture says it.
        std::string inner_path;    ///< Empty if the project cannot refer to it.
        std::uint64_t version = 0; ///< Of an effect or a material.
    };
    struct Folder {
        std::filesystem::path path;
        std::string name;
        std::vector<Folder> inside;
    };
    void scan(const project::Project& project);
    static Folder scan_folders(const std::filesystem::path& path, std::string name, int depth);
    void draw_path(const project::Project& project);
    void draw_tree(const Folder& folder, bool is_root);
    void draw_new_items();
    void draw_item_menu(const Item& item, bool is_start);
    void draw_tile(const Item& item, bool is_start, ImVec2 size, EffectPreviews& previews,
                   project::AssetLibrary* library);
    void draw_name_field(const Item& item, ImVec2 low, float width);
    void draw_delete_dialog(const project::Project& project);
    /// Files that are dropped onto the last widget go into this folder.
    void accept_files(const std::filesystem::path& folder);
    void open(const Item& item);
    void use_keys();
    void ask_to_delete();
    void look_for_users(const scene::Scene& open_scene);
    [[nodiscard]] std::vector<std::filesystem::path> selected() const {
        return {selected_.begin(), selected_.end()};
    }

    std::filesystem::path root_;
    std::filesystem::path folder_;
    std::vector<Item> items_;
    Folder folders_;
    std::set<std::filesystem::path> selected_;
    std::string search_;
    float seconds_until_scan_ = 0.0F;
    std::optional<std::filesystem::path> enter_; ///< To go to after drawing.
    std::optional<Request> request_;

    std::filesystem::path renamed_; ///< Empty when nothing gets a name.
    bool rename_starts_ = false;
    std::string new_name_;

    std::vector<std::filesystem::path> to_delete_;
    std::vector<std::filesystem::path> users_; ///< What refers to them.
    bool used_in_open_scene_ = false;
    bool open_delete_ = false;
    bool focused_ = false;
};

} // namespace nf::editor
