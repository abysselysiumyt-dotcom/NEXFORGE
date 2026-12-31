// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/unique_id.hpp"
#include "nexforge/ray/renderer.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

namespace nf {

/// Loads the pictures that particles use when they are first needed. Works like ModelCache.
class PictureCache {
  public:
    using Finder = std::function<std::optional<std::filesystem::path>(AssetId)>;

    struct Picture {
        ray::TextureHandle texture;
        ray::Extent size;
    };

    /// The renderer must outlive the cache.
    explicit PictureCache(ray::Renderer& renderer) : renderer_(renderer) {}
    PictureCache(const PictureCache&) = delete;
    PictureCache& operator=(const PictureCache&) = delete;
    ~PictureCache() { set_finder(nullptr); }

    /// Says where files are. Forgets all pictures.
    void set_finder(Finder finder);
    /// Null if there is no such picture. Valid until the next call of refresh() or set_finder().
    [[nodiscard]] const Picture* get(AssetId id);
    /// Why get() gave nothing. Empty if it did not fail.
    [[nodiscard]] std::string problem(AssetId id) const;
    /// Forgets pictures whose files have changed or moved, so that they are loaded again.
    void refresh();

  private:
    struct Entry {
        std::optional<Picture> picture;
        std::string problem;
        std::optional<std::filesystem::path> path;
        std::filesystem::file_time_type time;
    };
    [[nodiscard]] Entry load(AssetId id) const;

    ray::Renderer& renderer_;
    Finder finder_;
    std::unordered_map<AssetId, Entry, UniqueIdHash> entries_;
};

} // namespace nf
