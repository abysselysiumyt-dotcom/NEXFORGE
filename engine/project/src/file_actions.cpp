// SPDX-License-Identifier: Apache-2.0
#include "nexforge/project/file_actions.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/project/asset_library.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <system_error>

namespace nf::project {
namespace {

namespace fs = std::filesystem;

fs::path record_of(fs::path file) {
    file += fs::path(asset_file_extension);
    return file;
}

/// Everything in a folder that is not hidden, or the file itself.
std::vector<fs::path> files_in(const fs::path& path) {
    std::error_code error;
    if (!fs::is_directory(path, error)) {
        return {path};
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(path, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        const bool hidden = display_path(it->path().filename()).starts_with('.');
        if (it->is_directory(ignored)) {
            if (hidden) {
                it.disable_recursion_pending();
            }
        } else if (!hidden) {
            files.push_back(it->path());
        }
    }
    return files;
}

/// Whether it is one of these files, or in one of these folders.
bool is_among(const fs::path& path, const std::vector<fs::path>& files) {
    return std::ranges::any_of(files, [&](const fs::path& f) { return is_within(path, f); });
}

} // namespace

bool is_within(const fs::path& path, const fs::path& folder) {
    const fs::path inner = path.lexically_normal().lexically_relative(folder.lexically_normal());
    return !inner.empty() && *inner.begin() != "..";
}

fs::path free_path(const fs::path& folder, std::string_view name, std::string_view extension) {
    std::error_code error;
    fs::path path = folder / path_from_utf8(std::string(name) + std::string(extension));
    for (int number = 2; fs::exists(path, error) || fs::exists(record_of(path), error); ++number) {
        path = folder / path_from_utf8(std::format("{} {}{}", name, number, extension));
    }
    return path;
}

Status move_file(const fs::path& from, const fs::path& to) {
    std::error_code error;
    if (!fs::exists(from, error)) {
        return make_error(ErrorCode::NotFound, "'{}' is gone", display_path(from));
    }
    if (from.lexically_normal() == to.lexically_normal()) {
        return {};
    }
    if (is_within(to, from)) {
        return make_error(ErrorCode::InvalidArgument, "A folder cannot be moved into itself");
    }
    // On Windows, "rock" and "Rock" are the same file, which may still be renamed.
    if (fs::exists(to, error) && !fs::equivalent(from, to, error)) {
        return make_error(ErrorCode::InvalidArgument, "There already is something named '{}'",
                          display_path(to.filename()));
    }
    fs::rename(from, to, error);
    if (error) {
        return make_error(ErrorCode::Io, "Cannot move '{}' to '{}': {}", display_path(from),
                          display_path(to), error.message());
    }
    if (fs::exists(record_of(from), error)) {
        fs::rename(record_of(from), record_of(to), error);
        // If only this fails, AssetLibrary still recognises the file by its contents.
    }
    return {};
}

Result<fs::path> duplicate_file(const fs::path& file) {
    std::error_code error;
    const bool folder = fs::is_directory(file, error);
    // "Rock 2" is followed by "Rock 3" and not by "Rock 2 2".
    std::string name = display_path(folder ? file.filename() : file.stem());
    const std::size_t space = name.find_last_not_of("0123456789");
    if (space != std::string::npos && space > 0 && space + 1 < name.size() && name[space] == ' ') {
        name.resize(space);
    }
    const fs::path copy =
        free_path(file.parent_path(), name, folder ? "" : display_path(file.extension()));
    if (folder) {
        fs::copy(file, copy, fs::copy_options::recursive, error);
    } else {
        fs::copy_file(file, copy, error);
    }
    if (error) {
        return make_error(ErrorCode::Io, "Cannot copy '{}': {}", display_path(file),
                          error.message());
    }
    if (folder) { // With the IDs of the originals, it would not be clear which one is meant.
        for (const fs::path& each : files_in(copy)) {
            if (each.extension() == fs::path(asset_file_extension)) {
                fs::remove(each, error);
            }
        }
    }
    return copy;
}

Result<fs::path> trash_file(const fs::path& project, const fs::path& file) {
    const fs::path trash = project / fs::path(trash_folder);
    std::error_code error;
    fs::create_directories(trash, error);
    const bool folder = fs::is_directory(file, error);
    const fs::path place = free_path(trash, display_path(folder ? file.filename() : file.stem()),
                                     folder ? "" : display_path(file.extension()));
    NF_RETURN_IF_ERROR(move_file(file, place));
    return place;
}

std::vector<std::string> ids_of(const fs::path& project, const std::vector<fs::path>& files) {
    constexpr std::uintmax_t largest_record = 64ULL * 1024;
    std::vector<std::string> ids;
    for (const fs::path& path : files_in(project)) {
        if (path.extension() != fs::path(asset_file_extension) ||
            !is_among(fs::path(path).replace_extension(), files)) {
            continue;
        }
        // The record is small and ours. Its ID is the text after "id".
        if (const auto text = read_file(path, largest_record)) {
            const std::size_t field = text.value().find("\"id\"");
            const std::size_t begin =
                field == std::string::npos ? field : text.value().find('"', field + 4);
            const std::size_t end =
                begin == std::string::npos ? begin : text.value().find('"', begin + 1);
            if (end != std::string::npos && end > begin + 8) {
                ids.push_back(text.value().substr(begin + 1, end - begin - 1));
            }
        }
    }
    return ids;
}

bool mentions(std::string_view text, const std::vector<std::string>& ids) {
    return std::ranges::any_of(
        ids, [&](const std::string& id) { return text.find(id) != std::string_view::npos; });
}

std::vector<fs::path> users_of(const fs::path& project, const std::vector<fs::path>& files) {
    constexpr std::uintmax_t largest_file = 256ULL * 1024 * 1024;
    const std::vector<std::string> ids = ids_of(project, files);
    std::vector<fs::path> users;
    if (ids.empty()) {
        return users;
    }
    for (const fs::path& path : files_in(project)) {
        const bool may_refer =
            path.extension() == ".nfscene" || is_effect_file(path) || is_material_file(path);
        if (!may_refer || is_among(path, files)) {
            continue;
        }
        if (const auto text = read_file(path, largest_file); text && mentions(text.value(), ids)) {
            users.push_back(path);
        }
    }
    std::ranges::sort(users);
    return users;
}

} // namespace nf::project
