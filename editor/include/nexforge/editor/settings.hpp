// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace nf::editor {

/// How the scene is drawn in the viewport.
enum class PictureQuality {
    Fast,   ///< For slow computers.
    Smooth, ///< With smooth edges.
    Best,   ///< Also at twice the width and height of the screen, and then made smaller.
};

/// What Studio remembers about its user.
struct Settings {
    /// Folders of projects, the last one used first.
    std::vector<std::filesystem::path> recent_projects;
    /// Nothing until the user chooses. Then it depends on the graphics card.
    std::optional<PictureQuality> quality;

    static constexpr std::size_t max_recent = 12;
    void add_recent(const std::filesystem::path& folder);
    void remove_recent(const std::filesystem::path& folder);

    [[nodiscard]] Status save(const std::filesystem::path& file) const;
    /// A missing file gives the defaults.
    [[nodiscard]] static Result<Settings> load(const std::filesystem::path& file);
};

} // namespace nf::editor
