// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "effect_previews.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/editor/document.hpp"
#include "nexforge/editor/gizmo.hpp"
#include "nexforge/editor/mesh_editor.hpp"
#include "nexforge/editor/rig_editor.hpp"
#include "nexforge/editor/settings.hpp"
#include "nexforge/project/asset_library.hpp"
#include "nexforge/project/project.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/model_cache.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"
#include "nexforge/scene_renderer/skinned_model.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Shows an error from a user's action in the console.
void report(const Status& status);

/// Something that the user can create from a menu.
struct NewEntity {
    const char* name = "";
    scene::Components components;
    /// Seen from the parent, or in the world. Shapes look for a free place there.
    scene::Transform place;
    bool whole_sky = false;                     ///< Several entities instead. Ignores the rest.
    std::optional<scene::Effect> effect = {};   ///< The same.
    std::optional<scene::WaterKind> water = {}; ///< The same.
};
[[nodiscard]] const char* icon_of(scene::Effect effect);
/// Draws the menu items for all of them. Returns the one that was chosen.
[[nodiscard]] std::optional<NewEntity> draw_create_items();
/// Adds one below `parent`, or at a free place at the top level if that is not valid.
void create(Document& document, NewEntity what, scene::EntityId parent);

class ViewportPanel;

class HierarchyPanel {
  public:
    void draw(Document& document);
    /// Lets the user edit the name of the selected entity in place.
    void start_renaming(const Document& document);
    [[nodiscard]] bool focused() const { return focused_; }

  private:
    void draw_entity(Document& document, scene::Entity entity, int depth);
    void draw_name_editor(scene::EntityId id);
    /// A plain list of the entities whose name contains what was searched for.
    void draw_matches(Document& document);
    void accept_drop(scene::EntityId new_parent);

    bool focused_ = false;
    scene::EntityId last_selection_;
    scene::EntityId renaming_;
    bool focus_name_ = false;
    std::string new_name_;
    std::string search_;
    /// A change to make after the tree was drawn, since it must not change during that.
    std::function<void(Document&)> change_;
};

/// What the inspector shows about models, materials and pictures.
struct ModelFiles {
    ModelCache& models;
    MaterialCache& materials;
    PictureCache& pictures;
    const project::AssetLibrary* library; ///< Null without a project.
};

class InspectorPanel {
  public:
    void draw(Document& document, const ModelFiles& files, ViewportPanel& viewport);

    /// The user wants a picture for the particles of an entity.
    struct PictureWish {
        scene::EntityId entity;
        std::filesystem::path file; ///< In the project. Empty: import one first.
    };
    /// The user wants another material for an entity.
    struct MaterialWish {
        enum class Kind { Use, None, New, Edit } kind;
        scene::EntityId entity;
        std::filesystem::path file = {}; ///< For Use.
    };
    [[nodiscard]] std::optional<MaterialWish> take_material_wish() {
        return std::exchange(material_wish_, std::nullopt);
    }
    /// Gives each one once.
    [[nodiscard]] std::optional<PictureWish> take_picture_wish() {
        return std::exchange(picture_wish_, std::nullopt);
    }

  private:
    void draw_transform(Document& document, scene::Entity entity);
    void draw_shape(Document& document, scene::Entity entity, const ModelFiles& files,
                    ViewportPanel& viewport);
    void draw_material_choice(const std::optional<AssetId>& material, const ModelFiles& files);
    void draw_light(Document& document, scene::Entity entity);
    /// Sky, clouds and fog.
    void draw_sky(Document& document, scene::Entity entity);
    void draw_particles(Document& document, scene::Entity entity, const ModelFiles& files);
    void draw_water(Document& document, scene::Entity entity);
    /// Returns whether the picture was removed.
    bool draw_picture_choice(const scene::ParticlesComponent& particles, const ModelFiles& files);
    void draw_model(Document& document, scene::Entity entity, const ModelFiles& files);
    void draw_body(Document& document, scene::Entity entity);
    /// A bone, or the bones that bend the entity.
    void draw_bones(Document& document, scene::Entity entity);
    void draw_add_button(Document& document, scene::Entity entity);

    std::optional<PictureWish> picture_wish_;
    std::optional<MaterialWish> material_wish_;
    scene::EntityId edited_;
    std::string name_;
    /// The angles as the user typed them, and the rotation that they gave. Many angles
    /// give the same rotation, so without this the numbers would jump while typing.
    Vec3 degrees_;
    Quat degrees_rotation_;
};

class ConsolePanel {
  public:
    explicit ConsolePanel(std::shared_ptr<MemorySink> log) : log_(std::move(log)) {}
    void draw();
    /// The newest message, for the status bar. Null if there is none.
    [[nodiscard]] const LogRecord* latest();

  private:
    void update();

    std::shared_ptr<MemorySink> log_;
    std::uint64_t revision_ = 0;
    std::vector<LogRecord> records_;
    bool show_info_ = true;
    bool show_warnings_ = true;
    bool show_errors_ = true;
    std::string search_;
};

/// Shows the files of the project.
class FilesPanel {
  public:
    /// What the user wants done with a file.
    struct Request {
        enum class Kind {
            OpenScene,
            SetStartScene,
            AddModel,
            AddEffect,
            OpenMaterial,
            ImportModel
        } kind;
        std::filesystem::path file; ///< Empty for ImportModel.
    };

    /// `project` is null when none is open.
    [[nodiscard]] std::optional<Request>
    draw(const project::Project* project, EffectPreviews& previews, project::AssetLibrary* library);
    /// Shows new files right away instead of within a second.
    void refresh() { seconds_until_scan_ = 0.0F; }
    /// Goes to a folder of the project.
    void show(const std::filesystem::path& folder) {
        folder_ = folder;
        search_.clear();
        refresh();
    }

  private:
    struct Item {
        std::filesystem::path path;
        std::string name;
        std::string inner_path; ///< Empty if the project cannot refer to it.
        bool is_folder = false;
        bool is_scene = false;
        bool is_model = false;
        bool is_effect = false;
        bool is_picture = false;
        bool is_material = false;
        std::uint64_t version = 0; ///< Of an effect or a material.
    };
    void scan(const project::Project& project);
    void draw_path(const project::Project& project);
    /// Returns whether the item was double-clicked.
    bool draw_tile(const Item& item, bool is_start, float width, EffectPreviews& previews,
                   project::AssetLibrary* library);
    void draw_new_dialog(const project::Project& project);

    std::filesystem::path root_;
    std::filesystem::path folder_;
    std::vector<Item> items_;
    std::string search_;
    float seconds_until_scan_ = 0.0F;
    bool new_is_scene_ = false;
    bool open_new_dialog_ = false;
    std::string new_name_;
    std::string problem_;
};

/// Drags a model file, given as UTF-8 text.
inline constexpr const char* model_payload = "NEXFORGE_MODEL";

class ViewportPanel {
  public:
    /// Both must outlive the panel.
    ViewportPanel(ray::Renderer& renderer, ModelCache& models)
        : renderer_(renderer), picker_(&models),
          rig_([&models](const scene::Scene& scene, scene::Entity entity) {
              return skin_surface(scene, entity, &models);
          }) {}
    ViewportPanel(const ViewportPanel&) = delete;
    ViewportPanel& operator=(const ViewportPanel&) = delete;
    ~ViewportPanel();

    /// With `playing`, only the camera can be used.
    [[nodiscard]] Status draw(Document& document, bool playing);

    /// A model file, an effect or a material that the user let go over the picture.
    struct Drop {
        std::filesystem::path file; ///< Of a model. Empty if it is something else.
        std::string effect;         ///< The key of an EffectSource.
        Vec3 place;
        std::filesystem::path material = {};
        scene::EntityId on = {}; ///< What is there.
    };
    /// Gives each one once.
    [[nodiscard]] std::optional<Drop> take_drop() { return std::exchange(drop_, std::nullopt); }
    /// What is in the middle of the picture: a good place for something new.
    [[nodiscard]] Vec3 middle(const scene::Scene& scene) const;

    void set_tool(Tool tool) {
        if (!gizmo_.dragging()) {
            gizmo_.tool = tool;
        }
    }
    // --- Modeling the shape of the selected entity.

    [[nodiscard]] bool modeling() const { return mesh_editor_.active(); }
    /// A tool follows the mouse until a click.
    [[nodiscard]] bool tool_running() const {
        return mesh_editor_.running() != MeshEditor::Tool::None || box_from_.has_value() ||
               rig_tool_running();
    }
    /// Starts with the selected entity, or stops.
    void toggle_modeling(Document& document);
    void stop_modeling(Document& document) { mesh_editor_.leave(document); }
    /// Handles the keys for modeling. Call only while modeling, and not while the user types.
    void modeling_keys(Document& document);

    /// The entity whose shape is being modeled. Not valid if there is none.
    [[nodiscard]] scene::EntityId modeled() const { return mesh_editor_.entity(); }

    // --- Rigging the selected object.

    /// The mouse places bones and paints weights.
    bool rigging = false;
    /// Shows all bones. Otherwise only those of a skeleton of which one is selected.
    bool show_bones = false;
    [[nodiscard]] RigEditor& rig() { return rig_; }
    /// Handles the keys for that, like modeling_keys().
    void rig_keys(Document& document);
    /// Shows why something did not work, for some seconds.
    void tell(const Status& status);

    /// Shows only what players would see.
    bool clean = false;
    /// For the corner at the top right. The first line is the largest. Empty hides it.
    std::vector<std::string> statistics;
    /// Effects run all the time, and not only while playing.
    bool live_effects = true;
    bool show_grid = true;
    /// Sky and fog. Without them, slow computers are faster.
    bool show_sky = true;
    PictureQuality quality = PictureQuality::Smooth;
    /// Drag in even steps without holding Ctrl.
    bool snap = false;
    /// Moves the camera while W, A, S, D, Q or E are held. Call it in every frame.
    /// `allowed` is false when the keys mean something else, for example while typing.
    void fly(bool allowed);
    /// The camera is moving, so frames should follow each other without pauses.
    [[nodiscard]] bool flying() const { return flying_; }
    /// Points the camera at an entity.
    void focus_on(const Document& document, scene::EntityId id);
    /// Moves the camera so that the object with bones fills the picture.
    void frame_rig(const Document& document);
    [[nodiscard]] bool focused() const { return focused_; }

    /// What Ray has to draw for this panel. Nothing while the panel is hidden.
    [[nodiscard]] std::optional<ray::OffscreenView> view(const SceneRenderer::Picture& picture);
    [[nodiscard]] ray::Extent extent() const { return extent_; }
    /// With how many pixels the scene is drawn. This depends on the quality.
    [[nodiscard]] ray::Extent drawn_extent() const { return drawn_; }
    /// The picture can be seen.
    [[nodiscard]] bool shown() const { return shown_; }
    [[nodiscard]] const scene::OrbitCamera& camera() const { return camera_; }
    void set_camera(const scene::OrbitCamera& camera) { camera_ = camera; }
    /// Menu items for the quality.
    void draw_quality_items();

  private:
    void move_camera(float height);
    [[nodiscard]] ViewportMapping mapping() const;
    [[nodiscard]] Pointer pointer() const;
    void use_mouse(Document& document);
    void accept_drop(const scene::Scene& scene);
    /// The surface that a ray meets, or the ground, or a point in front of the camera.
    [[nodiscard]] Vec3 place_at(const scene::Scene& scene, const geometry::Ray& ray) const;
    /// The light whose symbol is at this point on the screen.
    [[nodiscard]] scene::EntityId light_at(const scene::Scene& scene, Vec2 point) const;
    void draw_lights(const Document& document) const;
    void draw_overlay(const Document& document) const;
    void draw_gizmo() const;
    /// A line of help at the bottom left.
    void draw_hint(const char* hint) const;
    void draw_toolbar(Document& document);
    void draw_statistics();

    void sync_rig(const Document& document);
    [[nodiscard]] bool rig_tool_running() const;
    [[nodiscard]] scene::EntityId bone_at(const scene::Scene& scene, Vec2 point) const;
    /// Where the mouse points to, as far away as this place.
    [[nodiscard]] Vec3 beside_camera(Vec3 place) const;
    /// Returns whether the mouse is busy with a joint.
    bool place_joints(Document& document);
    void paint_with_mouse(Document& document);
    void draw_bones(const Document& document) const;
    [[nodiscard]] const char* rig_hint() const;
    void draw_message() const;
    void model_with_mouse(Document& document);
    void draw_mesh();
    void draw_modeling_tools(Document& document);
    void draw_modeling_menu(Document& document);
    void begin_tool(Document& document, MeshEditor::Tool tool);
    void act(Document& document, MeshEditor::Action action);

    ray::Renderer& renderer_;
    /// Makes the texture that the scene is drawn into.
    [[nodiscard]] Status make_texture(ray::Extent wanted);

    ray::TextureHandle texture_;
    ray::Extent extent_;                 ///< On the screen.
    Mat4 last_camera_;                   ///< Of the last picture.
    Vec2 last_drift_;                    ///< The same, for the clouds.
    ray::Extent drawn_;                  ///< Of the texture.
    std::optional<PictureQuality> made_; ///< The quality that the texture is for.
    bool shown_ = false;
    bool focused_ = false;
    bool flying_ = false;
    Vec2 corner_; ///< Top left of the picture on the screen.
    ScenePicker picker_;
    std::optional<Drop> drop_;
    MeshEditor mesh_editor_;
    RigEditor rig_;
    std::optional<RigEditor::Joint> joint_; ///< That is being dragged.
    Vec3 joint_offset_;                     ///< From the mouse to it.
    bool extending_ = false;                ///< The next click ends a new bone.
    std::pair<scene::EntityId, RigEditor::Mode> last_rig_{{}, RigEditor::Mode::Build};
    std::optional<Vec2> box_from_;   ///< Where the user began to draw a box to select with.
    std::optional<Vec2> right_from_; ///< Where the right button went down.
    float statistics_width_ = 0.0F;  ///< With the space beside it.
    std::string message_;
    double message_until_ = 0.0;
    Gizmo gizmo_;
    bool hide_gizmo_ = false;
    scene::OrbitCamera camera_{{0.0F, 0.9F, 0.0F}, 7.0F, radians(30.0F), radians(8.0F)};
};

} // namespace nf::editor
