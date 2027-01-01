// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/core/unique_id.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/// What people do with the files of a project. All of it keeps the records with the IDs next to
/// their files, so that scenes still find what they use. Run AssetLibrary::scan() afterwards.
namespace nf::project {

/// A path in the folder that is not used yet: the name itself, or "name 2" and so on. The
/// extension begins with a dot, or is empty.
[[nodiscard]] std::filesystem::path free_path(const std::filesystem::path& folder,
                                              std::string_view name, std::string_view extension);

/// Moves or renames a file, or a folder with everything in it. Never replaces anything.
[[nodiscard]] Status move_file(const std::filesystem::path& from, const std::filesystem::path& to);

/// Copies it next to itself under another name. The copies become assets of their own. Returns
/// the copy.
[[nodiscard]] Result<std::filesystem::path> duplicate_file(const std::filesystem::path& file);

/// Where deleted files go. Hidden, so that nothing in it counts as part of the project.
inline constexpr std::string_view trash_folder = ".trash";
/// Moves it there. Returns its place.
[[nodiscard]] Result<std::filesystem::path> trash_file(const std::filesystem::path& project,
                                                       const std::filesystem::path& file);

/// The IDs of these files and of all files in these folders, as text. Those that were never used
/// have none.
[[nodiscard]] std::vector<std::string> ids_of(const std::filesystem::path& project,
                                              const std::vector<std::filesystem::path>& files);
/// Whether one of them is in the text of a scene, effect or material.
[[nodiscard]] bool mentions(std::string_view text, const std::vector<std::string>& ids);

/// The scenes, effects and materials of a project that refer to one of these files, or to a file
/// in one of these folders. The files themselves do not count.
[[nodiscard]] std::vector<std::filesystem::path>
users_of(const std::filesystem::path& project, const std::vector<std::filesystem::path>& files);

/// Whether a path is the folder itself or somewhere in it.
[[nodiscard]] bool is_within(const std::filesystem::path& path,
                             const std::filesystem::path& folder);

} // namespace nf::project
