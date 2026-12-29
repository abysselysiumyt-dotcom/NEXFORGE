// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/unique_id.hpp"
#include "nexforge/model/model.hpp"
#include "nexforge/ray/renderer.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nf {

/// Loads the models that scenes use when they are first needed, and keeps them on the GPU.
class ModelCache {
  public:
    using Finder = std::function<std::optional<std::filesystem::path>(AssetId)>;

    struct Model {
        model::Model data;                   ///< Without the images, which are only on the GPU.
        std::vector<ray::MeshHandle> meshes; ///< In the order of data.meshes.
        std::vector<ray::MaterialHandle> materials; ///< In the order of data.materials.
        std::vector<ray::TextureHandle> textures;
    };

    /// The renderer must outlive the cache.
    explicit ModelCache(ray::Renderer& renderer) : renderer_(renderer) {}
    ModelCache(const ModelCache&) = delete;
    ModelCache& operator=(const ModelCache&) = delete;
    ~ModelCache() { clear(); }

    /// Says where files are. Forgets all models, since they may be from another project.
    void set_finder(Finder finder);

    /// Loads the model if needed, which can take a moment. Null if that is not possible.
    /// Valid until the next call of refresh() or set_finder().
    [[nodiscard]] const Model* get(AssetId id);
    /// Why get() gave nothing. Empty if it did not fail.
    [[nodiscard]] std::string problem(AssetId id) const;

    /// Forgets models whose files have changed or moved, so that they are loaded again.
    void refresh();

  private:
    struct Entry {
        std::unique_ptr<Model> model; ///< Null after a problem.
        std::string problem;
        std::optional<std::filesystem::path> path;
        std::filesystem::file_time_type time;
    };

    void clear();
    [[nodiscard]] Entry load(AssetId id) const;
    [[nodiscard]] Status upload(Model& model) const;
    void release(const Entry& entry) const;

    ray::Renderer& renderer_;
    Finder finder_;
    std::unordered_map<AssetId, Entry, UniqueIdHash> entries_;
};

} // namespace nf
