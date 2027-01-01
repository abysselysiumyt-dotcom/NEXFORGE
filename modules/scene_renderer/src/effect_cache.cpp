// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/effect_cache.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <system_error>
#include <utility>

namespace nf {
namespace {

std::filesystem::file_time_type time_of(const std::optional<std::filesystem::path>& path) {
    std::error_code error;
    return path ? std::filesystem::last_write_time(*path, error)
                : std::filesystem::file_time_type{};
}

} // namespace

void EffectCache::set_finder(Finder finder) {
    entries_.clear();
    finder_ = std::move(finder);
}

const scene::Scene* EffectCache::get(AssetId id) {
    const auto [found, is_new] = entries_.try_emplace(id);
    Entry& entry = found->second;
    if (is_new) {
        entry.path = finder_ ? finder_(id) : std::nullopt;
        entry.time = time_of(entry.path);
        if (!entry.path) {
            entry.problem =
                "The file of an effect is not in the project any more. Its ID is " + id.to_string();
        } else if (auto scene = scene::load_scene(*entry.path); !scene) {
            entry.problem = scene.error().message;
        } else if (const Status status = scene::check_effect(scene.value()); !status) {
            entry.problem = display_path(entry.path->filename()) + ": " + status.error().message;
        } else {
            entry.scene = std::move(scene).value();
        }
        if (!entry.problem.empty()) {
            log::error("effects", "{}", entry.problem);
        }
    }
    return entry.scene ? &*entry.scene : nullptr;
}

std::string EffectCache::problem(AssetId id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? "" : found->second.problem;
}

void EffectCache::refresh() {
    std::erase_if(entries_, [this](const auto& item) {
        const auto& [id, entry] = item;
        const auto path = finder_ ? finder_(id) : std::nullopt;
        return path != entry.path || time_of(path) != entry.time;
    });
}

} // namespace nf
