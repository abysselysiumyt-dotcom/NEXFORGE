// SPDX-License-Identifier: Apache-2.0
#include "effect_source.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/scene/scene_file.hpp"

#include <algorithm>

namespace nf::editor {
namespace {

constexpr std::string_view template_prefix = "template/";
constexpr std::string_view file_prefix = "file/";

} // namespace

std::string EffectSource::name() const {
    return ready_made ? scene::name_of(*ready_made) : display_path(file.stem());
}

std::string EffectSource::key() const {
    return ready_made ? std::string(template_prefix) + scene::name_of(*ready_made)
                      : std::string(file_prefix) + display_path(file);
}

std::optional<EffectSource> EffectSource::from_key(std::string_view key) {
    if (key.starts_with(file_prefix)) {
        return EffectSource{std::nullopt, path_from_utf8(key.substr(file_prefix.size()))};
    }
    for (const scene::Effect effect : scene::all_effects) {
        const EffectSource source{effect, {}};
        if (source.key() == key) {
            return source;
        }
    }
    return std::nullopt;
}

Result<scene::Scene> EffectSource::load() const {
    if (ready_made) {
        scene::Scene scene;
        scene::add_effect(scene, *ready_made, {});
        return scene;
    }
    auto scene = scene::load_scene(file);
    if (scene) {
        if (const Status status = scene::check_effect(scene.value()); !status) {
            return make_error(ErrorCode::InvalidArgument, "{}: {}", display_path(file.filename()),
                              status.error().message);
        }
    }
    return scene;
}

} // namespace nf::editor
