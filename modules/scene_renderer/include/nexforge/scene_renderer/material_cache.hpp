// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/unique_id.hpp"
#include "nexforge/material/program.hpp"
#include "nexforge/ray/renderer.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nf {

/// Loads the materials that scenes use when they are first needed, with their pictures, and
/// keeps them on the GPU. Materials that only differ in numbers share a shader.
class MaterialCache {
  public:
    using Finder = std::function<std::optional<std::filesystem::path>(AssetId)>;

    struct Material {
        ray::MaterialHandle handle;
        bool holes = false;
        bool moves = false;
        bool double_sided = false;
        float mask_clip = 0.5F;
        bool casts_shadow = true;
        /// What is wrong with its nodes, also pictures that cannot be read.
        std::vector<material::Program::Problem> problems;
    };

    /// The renderer must outlive the cache.
    explicit MaterialCache(ray::Renderer& renderer) : renderer_(renderer) {}
    MaterialCache(const MaterialCache&) = delete;
    MaterialCache& operator=(const MaterialCache&) = delete;
    ~MaterialCache() { set_finder(nullptr); }

    /// Says where materials and pictures are. Forgets everything.
    void set_finder(Finder finder);
    /// Null if it cannot be used. Valid until something else is called.
    [[nodiscard]] const Material* get(AssetId id);
    /// Why get() gave nothing. Empty if it did not fail.
    [[nodiscard]] std::string problem(AssetId id) const;
    /// The picture of a node as it was loaded, for showing it. Nothing if there is none.
    [[nodiscard]] std::optional<ray::TextureHandle> picture(const material::Node& node);

    /// Uses this graph from now on, whatever is in the file. Also loads the pictures of nodes
    /// that are not connected. Quick when only numbers changed.
    void edit(AssetId id, const material::Graph& graph);
    /// The file has the same now, so that its changes count again.
    void settle(AssetId id);

    /// Loads files again that have changed or moved.
    void refresh();

    /// How many shaders there are at the moment.
    [[nodiscard]] std::size_t shader_count() const { return shaders_.size(); }

  private:
    struct File {
        std::optional<std::filesystem::path> path;
        std::filesystem::file_time_type time;
        friend bool operator==(const File&, const File&) = default;
    };
    struct Entry {
        File file;
        bool edited = false;
        bool whole = false; ///< Loads also pictures that are not connected, to show them.
        std::optional<material::Graph> graph;
        std::string code; ///< Key of its shader. Empty if it has none.
        std::vector<material::Program::Picture> pictures;
        Material material;
        std::string problem;
    };
    struct Picture {
        File file;
        ray::TextureHandle texture; ///< The default one after a problem.
        std::string problem;
    };
    struct Shader {
        ray::ShaderHandle handle;
        std::string problem; ///< Of compiling it.
    };
    /// The same file can be needed in several ways.
    struct PictureKey {
        AssetId id;
        bool colour = true;
        Wrap wrap = Wrap::Repeat;
        friend auto operator<=>(const PictureKey&, const PictureKey&) = default;
    };
    [[nodiscard]] static PictureKey key_for(const material::Program::Picture& picture);

    [[nodiscard]] File file_of(AssetId id) const;
    void load(AssetId id, Entry& entry);
    void apply(Entry& entry);
    void release(Entry& entry);
    /// All that it uses or shows.
    [[nodiscard]] static std::set<PictureKey> pictures_of(const Entry& entry);
    [[nodiscard]] const Picture& picture_for(PictureKey key);
    /// Forgets shaders and pictures that no material needs.
    void sweep();

    ray::Renderer& renderer_;
    Finder finder_;
    std::unordered_map<AssetId, Entry, UniqueIdHash> entries_;
    std::map<std::string, Shader, std::less<>> shaders_;
    std::map<PictureKey, Picture> pictures_;
};

} // namespace nf
