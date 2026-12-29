// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/recovery.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <system_error>

namespace nf::editor {
namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;

/// Says where a copy belongs. Lies next to it.
fs::path details_of(fs::path copy) { return copy.replace_extension(".json"); }

void remove_both(const fs::path& copy) {
    std::error_code ignored;
    // The scene first: details without a scene are ignored.
    fs::remove(copy, ignored);
    fs::remove(details_of(copy), ignored);
}

} // namespace

Recovery::Recovery(fs::path folder, std::uint32_t process_id,
                   std::function<bool(std::uint32_t)> is_running)
    : folder_(std::move(folder)), process_id_(process_id), is_running_(std::move(is_running)) {}

fs::path Recovery::own_copy() const { return folder_ / std::format("{}.nfscene", process_id_); }

Status Recovery::update(const Document& document, const fs::path& project) {
    if (!document.has_unsaved_changes()) {
        clear();
        return {};
    }
    if (has_copy_ && copied_revision_ == document.revision()) {
        return {};
    }
    std::error_code error;
    fs::create_directories(folder_, error);
    if (error) {
        return make_error(ErrorCode::Io, "Cannot create '{}'", display_path(folder_));
    }
    const Json details{{"original", display_path(document.path())},
                       {"project", display_path(project)}};
    NF_RETURN_IF_ERROR(
        write_file_atomic(details_of(own_copy()),
                          details.dump(2, ' ', false, Json::error_handler_t::replace) + "\n"));
    NF_RETURN_IF_ERROR(scene::save_scene(document.scene_to_save(), own_copy()));
    has_copy_ = true;
    copied_revision_ = document.revision();
    return {};
}

void Recovery::clear() {
    if (has_copy_) {
        remove_both(own_copy());
        has_copy_ = false;
    }
}

std::vector<Recovery::Found> Recovery::find() const {
    std::vector<Found> result;
    std::error_code error;
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
        const fs::path copy = it->path();
        const std::string stem = display_path(copy.stem());
        std::uint32_t owner = 0;
        const auto parsed = std::from_chars(stem.data(), stem.data() + stem.size(), owner);
        if (copy.extension() != ".nfscene" || parsed.ec != std::errc{} ||
            parsed.ptr != stem.data() + stem.size()) {
            continue;
        }
        // A copy with our own process ID is from an earlier program that had the same.
        if (owner == process_id_ ? has_copy_ : is_running_(owner)) {
            continue;
        }
        Found found{copy, {}, {}};
        if (const auto text = read_file(details_of(copy), 1024 * 1024)) {
            const Json details = Json::parse(text.value(), nullptr, false);
            const auto path_in = [&details](const char* field) {
                return details.is_object() && details.contains(field) && details[field].is_string()
                           ? path_from_utf8(details[field].get<std::string>())
                           : fs::path();
            };
            found.original = path_in("original");
            found.project = path_in("project");
        }
        result.push_back(std::move(found));
    }
    return result;
}

void Recovery::discard(const Found& found) const {
    // Process IDs are used again, so the old copy can have the same name as ours.
    if (!has_copy_ || found.copy != own_copy()) {
        remove_both(found.copy);
    }
}

} // namespace nf::editor
