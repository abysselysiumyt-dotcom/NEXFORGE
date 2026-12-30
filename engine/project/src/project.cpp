// SPDX-License-Identifier: Apache-2.0
#include "nexforge/project/project.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <system_error>

namespace nf::project {
namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;

constexpr std::string_view format_name = "nexforge-project";
constexpr std::uintmax_t max_file_size = 1024 * 1024;

/// Splits at `/`. "a//b" gives an empty part, which is not a valid name.
std::vector<std::string_view> split(std::string_view path) {
    std::vector<std::string_view> parts;
    while (true) {
        const auto end = path.find('/');
        parts.push_back(path.substr(0, end));
        if (end == std::string_view::npos) {
            return parts;
        }
        path.remove_prefix(end + 1);
    }
}

std::optional<std::string> inner_path_problem(std::string_view path) {
    for (const std::string_view part : split(path)) {
        if (const auto problem = file_name_problem(part)) {
            return problem;
        }
    }
    return std::nullopt;
}

Error damaged(const fs::path& file, std::string_view what) {
    return make_error(ErrorCode::InvalidArgument, "{}: {}", display_path(file), what);
}

} // namespace

std::optional<std::string> file_name_problem(std::string_view name) {
    if (name.empty()) {
        return "A name is needed";
    }
    if (name == "." || name == "..") {
        return "This name has a special meaning";
    }
    if (name.size() > 200) {
        return "The name is too long";
    }
    for (const char c : name) {
        if (static_cast<unsigned char>(c) < 32 ||
            std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) {
            return "A name cannot contain any of < > : \" / \\ | ? *";
        }
    }
    if (name.back() == '.' || name.back() == ' ' || name.front() == ' ') {
        return "A name cannot begin with a space, or end with a space or a dot";
    }
    // Windows keeps these for devices, also with an extension.
    std::string base(name.substr(0, name.find('.')));
    std::ranges::transform(base, base.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    constexpr std::array devices{"CON", "PRN", "AUX", "NUL"};
    const bool numbered = base.size() == 4 &&
                          (base.starts_with("COM") || base.starts_with("LPT")) && base[3] >= '1' &&
                          base[3] <= '9';
    if (numbered || std::ranges::find(devices, base) != devices.end()) {
        return "Windows does not allow this name";
    }
    return std::nullopt;
}

Result<Project> Project::create(const fs::path& folder, std::string name) {
    std::error_code error;
    if (fs::exists(folder, error) &&
        !(fs::is_directory(folder, error) && fs::is_empty(folder, error))) {
        return make_error(ErrorCode::InvalidArgument, "'{}' already exists and is not empty",
                          display_path(folder));
    }
    Project project;
    project.folder_ = fs::absolute(folder, error).lexically_normal();
    project.name_ = std::move(name);
    for (const char* inner : {"scenes", "assets"}) {
        fs::create_directories(project.folder_ / inner, error);
        if (error) {
            return make_error(ErrorCode::Io, "Cannot create '{}'",
                              display_path(project.folder_ / inner));
        }
    }
    NF_RETURN_IF_ERROR(project.save());
    return project;
}

Result<Project> Project::open(const fs::path& path) {
    std::error_code error;
    const fs::path file =
        fs::is_directory(path, error) ? path / path_from_utf8(project_file_name) : path;
    const auto text = read_file(file, max_file_size);
    if (!text) {
        return text.error();
    }
    Json root;
    try {
        root = Json::parse(text.value());
    } catch (const Json::exception& exception) {
        const std::string_view message = exception.what();
        const auto prefix_end = message.find("] ");
        return damaged(file, prefix_end == std::string_view::npos ? message
                                                                  : message.substr(prefix_end + 2));
    }
    if (!root.is_object() || !root.contains("format") || root["format"] != Json(format_name)) {
        return damaged(file, "This is not a NEXFORGE project");
    }
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_integer() || *version < 1) {
        return damaged(file, "version: should be a positive whole number");
    }
    if (*version > project_format_version) {
        return make_error(ErrorCode::Unsupported, "{} was made with a newer version of NEXFORGE",
                          display_path(file));
    }
    for (const auto& [key, value] : root.items()) {
        constexpr std::array known{"format", "version", "name", "start_scene"};
        if (std::ranges::find(known, key) == known.end()) {
            return damaged(file, std::format("has an unknown field \"{}\"", key));
        }
    }
    for (const char* field : {"name", "start_scene"}) {
        if (!root.contains(field) || !root[field].is_string()) {
            return damaged(file, std::format("{}: should be text", field));
        }
    }
    Project project;
    project.folder_ = fs::absolute(file, error).lexically_normal().parent_path();
    project.name_ = root["name"].get<std::string>();
    if (const auto set = project.set_start_scene(root["start_scene"].get<std::string>()); !set) {
        return damaged(file, "start_scene: " + set.error().message);
    }
    return project;
}

std::optional<fs::path> Project::find_folder(const fs::path& file) {
    std::error_code error;
    fs::path folder = fs::absolute(file, error).lexically_normal().parent_path();
    while (true) {
        if (fs::is_regular_file(folder / path_from_utf8(project_file_name), error)) {
            return folder;
        }
        if (folder == folder.parent_path()) {
            return std::nullopt;
        }
        folder = folder.parent_path();
    }
}

Status Project::save() const {
    std::string text;
    try {
        text = std::format("{{\n  \"format\": \"{}\",\n  \"version\": {},\n  \"name\": {},\n"
                           "  \"start_scene\": {}\n}}\n",
                           format_name, project_format_version, Json(name_).dump(),
                           Json(start_scene_).dump());
    } catch (const Json::exception&) {
        return make_error(ErrorCode::InvalidArgument, "The project's name is not valid UTF-8 text");
    }
    return write_file_atomic(folder_ / path_from_utf8(project_file_name), text);
}

Status Project::set_start_scene(std::string path) {
    if (const auto problem = inner_path_problem(path)) {
        return make_error(ErrorCode::InvalidArgument, "'{}' is not a path inside a project. {}",
                          path, *problem);
    }
    start_scene_ = std::move(path);
    return {};
}

Result<fs::path> Project::resolve(std::string_view inner_path) const {
    if (const auto problem = inner_path_problem(inner_path)) {
        return make_error(ErrorCode::InvalidArgument, "'{}' is not a path inside a project. {}",
                          inner_path, *problem);
    }
    return (folder_ / path_from_utf8(inner_path)).make_preferred();
}

std::optional<std::string> Project::inner_path(const fs::path& path) const {
    std::error_code error;
    const fs::path inner = fs::absolute(path, error).lexically_normal().lexically_relative(folder_);
    const std::u8string text = inner.generic_u8string();
    std::string result(text.begin(), text.end());
    // Also refuses "..", which means that it is outside.
    return inner_path_problem(result) ? std::nullopt : std::optional(std::move(result));
}

} // namespace nf::project
