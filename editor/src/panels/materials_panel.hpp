// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "effect_previews.hpp"
#include "nexforge/editor/material_editor.hpp"
#include "nexforge/project/asset_library.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"
#include "panels/material_graph.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace nf::editor {

/// Drags a material of the project, given as its path.
inline constexpr const char* material_payload = "NEXFORGE_MATERIAL";

/// Draws the last item as a ball with a material of the project, with its name below, and lets it
/// be dragged. Give the size of the whole tile.
void draw_material_tile(EffectPreviews& previews, project::AssetLibrary& library,
                        const std::filesystem::path& file, std::uint64_t version, ImVec2 size);

/// Everything in the tab "Materials": all materials, and the nodes, the details and a preview of
/// the one that is open. Changes are saved by themselves.
class MaterialsPanel {
  public:
    struct Request {
        enum class Kind {
            New,           ///< From a template.
            Open,          ///< A file.
            ImportPicture, ///< For the node.
            Use,           ///< Give the open material to what is selected in the scene.
            Rename,
            Delete ///< A file.
        } kind;
        std::size_t number = 0;
        std::filesystem::path file = {};
        std::string name = {};
    };
    struct Context {
        EffectPreviews& previews;
        MaterialCache& cache;
        project::AssetLibrary* library; ///< Null without a project.
        bool can_use;                   ///< Something in the scene could get the material.
    };

    explicit MaterialsPanel(ray::Renderer& renderer) : renderer_(renderer) {}
    MaterialsPanel(const MaterialsPanel&) = delete;
    MaterialsPanel& operator=(const MaterialsPanel&) = delete;
    ~MaterialsPanel();

    [[nodiscard]] std::optional<Request> draw(const Context& context);
    /// Draws the preview into its panel. `scenes` is used until the next call of collect().
    [[nodiscard]] std::optional<ray::OffscreenView> view(SceneRenderer& scenes, double seconds);
    /// The preview moves as time goes on.
    [[nodiscard]] bool moves() const { return moves_; }

    /// Goes on with what was open before, including its undo history.
    [[nodiscard]] Status open(AssetId id, const std::filesystem::path& file);
    /// Shows the gallery.
    [[nodiscard]] Status close(MaterialCache& cache);
    /// For another project.
    void forget();
    [[nodiscard]] std::optional<AssetId> opened() const {
        return open_ ? std::optional(open_->id) : std::nullopt;
    }
    [[nodiscard]] MaterialEditor* editor() { return open_ ? &open_->editor : nullptr; }

    /// Hands changes to the renderer, and saves them when nothing has changed for a moment.
    [[nodiscard]] Status update(MaterialCache& cache, float seconds);
    /// Something still has to be saved.
    [[nodiscard]] bool pending() const {
        return open_ && open_->saved_revision != open_->editor.revision();
    }
    [[nodiscard]] Status save(MaterialCache& cache);
    /// Notices that its file was moved, deleted, or changed by something else.
    [[nodiscard]] Status follow_file(const project::AssetLibrary& library);

    /// Undo, copy, delete and the like. Call while no dialog is open.
    void keys();
    /// To the selected nodes that show one.
    void give_picture(AssetId picture, const std::string& file_name);
    /// To a new node.
    void add_picture(AssetId picture, const std::string& file_name);

  private:
    enum class Ball { Sphere, Cube, Plane, Cylinder, Ring };
    struct Open {
        AssetId id;
        std::filesystem::path file;
        std::filesystem::file_time_type time;
        MaterialEditor editor;
        std::uint64_t shown_revision = 0;
        std::uint64_t saved_revision = 0;
        float since_change = 0.0F;
    };

    void draw_graph(const Context& context, std::optional<Request>& request);
    void draw_gallery(const Context& context, std::optional<Request>& request);
    void draw_details(const Context& context, std::optional<Request>& request);
    void draw_node(const Context& context, const material::Node& node,
                   std::optional<Request>& request);
    void draw_input(const material::Node& node, std::size_t input);
    void draw_picture(const Context& context, const material::Node& node,
                      std::optional<Request>& request);
    /// What counts for the whole material, such as its blend mode.
    void draw_settings();
    /// Whether somebody searches for a setting with this name, or for nothing.
    [[nodiscard]] bool matches(std::string_view label) const;
    void draw_preview();
    void draw_delete_dialog(std::optional<Request>& request);

    ray::Renderer& renderer_;
    std::optional<Open> open_;
    std::map<AssetId, MaterialEditor> closed_; ///< For their undo histories.
    MaterialGraphView graph_;
    std::optional<material::Graph> copied_;
    std::string name_;
    std::string search_; ///< For the details.
    bool naming_ = false;
    std::filesystem::path to_delete_;
    bool open_delete_ = false;
    std::string message_;
    double message_until_ = 0.0;
    std::uint64_t generation_ = 1; ///< Of the pictures of templates.

    scene::Scene stage_; ///< A shape under a sky.
    scene::Entity actor_;
    Ball ball_ = Ball::Sphere;
    scene::OrbitCamera camera_{{}, 1.75F, radians(25.0F), radians(12.0F)};
    ray::TextureHandle target_;
    ray::Extent target_size_;
    ray::Extent wanted_size_;
    bool preview_shown_ = false;
    bool moves_ = false;
};

} // namespace nf::editor
