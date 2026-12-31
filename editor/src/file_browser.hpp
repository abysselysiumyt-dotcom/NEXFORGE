// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// A dialog to choose a scene to open or to save to, a project, a folder, a
/// model, or a picture.
class FileBrowser {
  public:
    enum class Mode { Open, Save, Project, Folder, Model, Picture };

    /// Shows the dialog from the next frame on. `suggestion` is a folder or a file.
    void show(Mode mode, const std::filesystem::path& suggestion);
    [[nodiscard]] bool visible() const { return visible_; }
    [[nodiscard]] Mode mode() const { return mode_; }

    /// Call in every frame. Returns the file or folder once the user has chosen one.
    [[nodiscard]] std::optional<std::filesystem::path> draw();

  private:
    struct Item {
        std::filesystem::path path;
        std::string name;
        bool is_folder = false;
    };

    void enter(const std::filesystem::path& folder);
    /// Checks the typed name. Returns the file if it can be used right away.
    [[nodiscard]] std::optional<std::filesystem::path> confirm();
    void close();

    Mode mode_ = Mode::Open;
    bool visible_ = false;
    bool open_popup_ = false;
    bool ask_replace_ = false;
    bool focus_action_ = false; ///< Move to the Replace button, so that Enter presses it.
    std::filesystem::path folder_;
    std::string folder_text_;
    std::string name_;
    std::string problem_;
    std::vector<Item> items_;
};

} // namespace nf::editor
