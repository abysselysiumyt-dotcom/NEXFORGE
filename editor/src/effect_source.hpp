// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/effects.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace nf::editor {

/// Where an effect comes from: one of the ready-made templates, or a file.
struct EffectSource {
    std::optional<scene::Effect> ready_made;
    std::filesystem::path file; ///< Used if it is not a ready-made one.

    [[nodiscard]] std::string name() const;
    /// Text that stands for it, for example while it is dragged.
    [[nodiscard]] std::string key() const;
    [[nodiscard]] static std::optional<EffectSource> from_key(std::string_view key);
    /// A scene with the effect as its only entity at the top level.
    [[nodiscard]] Result<scene::Scene> load() const;
};

} // namespace nf::editor
