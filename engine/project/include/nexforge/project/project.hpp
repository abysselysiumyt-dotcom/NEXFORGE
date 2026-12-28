// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// The format is described in docs/project-format.md.
namespace nf::project {

inline constexpr std::string_view project_file_name = "project.nexforge";
/// Works like scene::scene_format_version.
inline constexpr int project_format_version = 1;

/// A folder with everything that belongs to one game.
///
/// Files inside are named by their path from the project's folder, always with `/`. So a
/// project can be moved, shared, and used on Windows and Linux.
class Project {
  public:
    /// Makes a new project. The folder must not exist yet, or be empty. The caller adds the
    /// start scene.
    [[nodiscard]] static Result<Project> create(const std::filesystem::path& folder,
                                                std::string name);
    /// Accepts the project's folder or its project file.
    [[nodiscard]] static Result<Project> open(const std::filesystem::path& path);
    /// Finds the project that a file belongs to by looking in the folders above it.
    [[nodiscard]] static std::optional<std::filesystem::path>
    find_folder(const std::filesystem::path& file);

    [[nodiscard]] Status save() const;

    [[nodiscard]] const std::filesystem::path& folder() const { return folder_; }
    [[nodiscard]] std::filesystem::path scenes_folder() const { return folder_ / "scenes"; }

    [[nodiscard]] const std::string& name() const { return name_; }
    /// The scene to open first, as a path inside the project.
    [[nodiscard]] const std::string& start_scene() const { return start_scene_; }
    /// Fails, without changing anything, if it is not a path inside a project.
    [[nodiscard]] Status set_start_scene(std::string path);

    /// Turns a path inside the project into a real one. Refuses anything that would lead
    /// outside, since projects may come from strangers.
    [[nodiscard]] Result<std::filesystem::path> resolve(std::string_view inner_path) const;
    /// The opposite. Nothing if the file is not inside the project.
    [[nodiscard]] std::optional<std::string> inner_path(const std::filesystem::path& path) const;

  private:
    Project() = default;

    std::filesystem::path folder_;
    std::string name_;
    std::string start_scene_ = "scenes/main.nfscene";
};

/// Says what is wrong with a name for a file or folder, or nothing if it works on every
/// system. Letters of all languages are fine.
[[nodiscard]] std::optional<std::string> file_name_problem(std::string_view name);

} // namespace nf::project
