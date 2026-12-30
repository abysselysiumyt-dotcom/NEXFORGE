// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/settings.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>

namespace nf::editor {

using Json = nlohmann::json;

namespace {

constexpr std::array quality_names{"fast", "smooth", "best"}; // In the order of PictureQuality.

} // namespace

void Settings::add_recent(const std::filesystem::path& folder) {
    remove_recent(folder);
    recent_projects.insert(recent_projects.begin(), folder);
    if (recent_projects.size() > max_recent) {
        recent_projects.resize(max_recent);
    }
}

void Settings::remove_recent(const std::filesystem::path& folder) {
    std::erase(recent_projects, folder);
}

Status Settings::save(const std::filesystem::path& file) const {
    Json root{{"recent_projects", Json::array()}};
    for (const auto& folder : recent_projects) {
        root["recent_projects"].push_back(display_path(folder));
    }
    if (quality) {
        root["picture_quality"] = quality_names.at(static_cast<std::size_t>(*quality));
    }
    // Paths that are not valid text, which Linux allows, are written approximately.
    return write_file_atomic(file, root.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

Result<Settings> Settings::load(const std::filesystem::path& file) {
    const auto text = read_file(file, 1024 * 1024);
    if (!text) {
        return text.error().code == ErrorCode::NotFound ? Result<Settings>(Settings{})
                                                        : text.error();
    }
    // Unlike in projects, unknown and damaged parts do not matter much. Keep the rest.
    const Json root = Json::parse(text.value(), nullptr, false);
    if (!root.is_object()) {
        return make_error(ErrorCode::InvalidArgument, "'{}' is damaged", display_path(file));
    }
    Settings settings;
    if (const auto recent = root.find("recent_projects");
        recent != root.end() && recent->is_array()) {
        for (const Json& folder : *recent) {
            if (folder.is_string() && settings.recent_projects.size() < max_recent) {
                settings.recent_projects.push_back(
                    path_from_utf8(folder.get_ref<const std::string&>()));
            }
        }
    }
    if (const auto quality = root.find("picture_quality");
        quality != root.end() && quality->is_string()) {
        const auto name = std::ranges::find(quality_names, quality->get_ref<const std::string&>());
        if (name != quality_names.end()) {
            settings.quality = static_cast<PictureQuality>(name - quality_names.begin());
        }
    }
    return settings;
}

} // namespace nf::editor
