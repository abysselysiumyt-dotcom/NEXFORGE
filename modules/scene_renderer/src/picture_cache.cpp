// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/picture_cache.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/core/log.hpp"

#include <span>
#include <system_error>
#include <utility>

namespace nf {
namespace {

constexpr std::uintmax_t max_file_size = 256ULL * 1024 * 1024;

std::filesystem::file_time_type time_of(const std::optional<std::filesystem::path>& path) {
    std::error_code error;
    return path ? std::filesystem::last_write_time(*path, error)
                : std::filesystem::file_time_type{};
}

} // namespace

void PictureCache::set_finder(Finder finder) {
    for (const auto& [id, entry] : entries_) {
        if (entry.picture) {
            (void)renderer_.destroy_texture(entry.picture->texture);
        }
    }
    entries_.clear();
    finder_ = std::move(finder);
}

const PictureCache::Picture* PictureCache::get(AssetId id) {
    auto found = entries_.find(id);
    if (found == entries_.end()) {
        found = entries_.emplace(id, load(id)).first;
        if (!found->second.problem.empty()) {
            log::error("pictures", "{}", found->second.problem);
        }
    }
    return found->second.picture ? &*found->second.picture : nullptr;
}

std::string PictureCache::problem(AssetId id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? "" : found->second.problem;
}

void PictureCache::refresh() {
    std::erase_if(entries_, [this](const auto& item) {
        const auto& [id, entry] = item;
        const auto path = finder_ ? finder_(id) : std::nullopt;
        if (path == entry.path && time_of(path) == entry.time) {
            return false;
        }
        if (entry.picture) {
            (void)renderer_.destroy_texture(entry.picture->texture);
        }
        return true;
    });
}

PictureCache::Entry PictureCache::load(AssetId id) const {
    Entry entry;
    entry.path = finder_ ? finder_(id) : std::nullopt;
    entry.time = time_of(entry.path);
    if (!entry.path) {
        entry.problem =
            "The file of a picture is not in the project any more. Its ID is " + id.to_string();
        return entry;
    }
    const auto file = read_file(*entry.path, max_file_size);
    if (!file) {
        entry.problem = file.error().message;
        return entry;
    }
    const auto image = decode_image(
        {reinterpret_cast<const std::uint8_t*>(file.value().data()), file.value().size()});
    if (!image) {
        entry.problem = display_path(entry.path->filename()) + ": " + image.error().message;
        return entry;
    }
    const auto texture = renderer_.create_texture(image.value(), {.srgb = true, .mipmaps = true});
    if (!texture) {
        entry.problem = display_path(entry.path->filename()) + ": " + texture.error().message;
        return entry;
    }
    entry.picture = Picture{texture.value(), {image.value().width, image.value().height}};
    return entry;
}

} // namespace nf
