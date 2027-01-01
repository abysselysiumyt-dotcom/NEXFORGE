// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/unique_id.hpp"
#include "nexforge/scene/scene.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

namespace nf {

/// Loads the effects that scenes refer to when they are first needed. Works like ModelCache.
class EffectCache {
  public:
    using Finder = std::function<std::optional<std::filesystem::path>(AssetId)>;

    /// Says where files are. Forgets all effects.
    void set_finder(Finder finder);
    /// A scene with one entity at the top level. Null if there is no such effect. Valid until the
    /// next call of refresh() or set_finder().
    [[nodiscard]] const scene::Scene* get(AssetId id);
    /// Why get() gave nothing. Empty if it did not fail.
    [[nodiscard]] std::string problem(AssetId id) const;
    /// Forgets effects whose files have changed or moved, so that they are loaded again.
    void refresh();

  private:
    struct Entry {
        std::optional<scene::Scene> scene;
        std::string problem;
        std::optional<std::filesystem::path> path;
        std::filesystem::file_time_type time;
    };
    Finder finder_;
    std::unordered_map<AssetId, Entry, UniqueIdHash> entries_;
};

} // namespace nf
