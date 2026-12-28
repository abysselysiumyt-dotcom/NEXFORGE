// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/log.hpp"
#include "nexforge/editor/document.hpp"
#include "nexforge/editor/gizmo.hpp"
#include "nexforge/scene/orbit_camera.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nf::editor {

/// Shows an error from a user's action in the console.
void report(const Status& status);

/// Menu items that add an entity below `parent`. Used by several menus.
void draw_create_menu(Document& document, scene::EntityId parent);

class HierarchyPanel {
  public:
    void draw(Document& document);
    /// Lets the user edit the name of the selected entity in place.
    void start_renaming(const Document& document);
    [[nodiscard]] bool focused() const { return focused_; }

  private:
    void draw_entity(Document& document, scene::Entity entity, int depth);
    void draw_name_editor(scene::EntityId id);
    void accept_drop(scene::EntityId new_parent);

    bool focused_ = false;
    scene::EntityId last_selection_;
    scene::EntityId renaming_;
    bool focus_name_ = false;
    std::string new_name_;
    /// A change to make after the tree was drawn, since it must not change during that.
    std::function<void(Document&)> change_;
};

class InspectorPanel {
  public:
    void draw(Document& document);

  private:
    void draw_transform(Document& document, scene::Entity entity);
    void draw_shape(Document& document, scene::Entity entity);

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

  private:
    std::shared_ptr<MemorySink> log_;
    std::uint64_t revision_ = 0;
    std::vector<LogRecord> records_;
    bool show_info_ = true;
    bool show_warnings_ = true;
    bool show_errors_ = true;
    std::string search_;
};

class ViewportPanel {
  public:
    explicit ViewportPanel(ray::Renderer& renderer) : renderer_(renderer) {}
    ViewportPanel(const ViewportPanel&) = delete;
    ViewportPanel& operator=(const ViewportPanel&) = delete;
    ~ViewportPanel();

    [[nodiscard]] Status draw(Document& document);
    void set_tool(Tool tool) {
        if (!gizmo_.dragging()) {
            gizmo_.tool = tool;
        }
    }
    bool show_grid = true;
    /// Points the camera at an entity.
    void focus_on(const Document& document, scene::EntityId id);
    [[nodiscard]] bool focused() const { return focused_; }

    /// What Ray has to draw for this panel. Nothing while the panel is hidden.
    [[nodiscard]] std::optional<ray::OffscreenView>
    view(std::span<const ray::DrawItem> draws) const;
    [[nodiscard]] ray::Extent extent() const { return extent_; }

  private:
    void move_camera(float height);
    [[nodiscard]] ViewportMapping mapping() const;
    [[nodiscard]] Pointer pointer() const;
    void use_mouse(Document& document);
    void draw_overlay(const Document& document) const;
    void draw_toolbar();

    ray::Renderer& renderer_;
    ray::TextureHandle texture_;
    ray::Extent extent_;
    bool shown_ = false;
    bool focused_ = false;
    Vec2 corner_; ///< Top left of the picture on the screen.
    ScenePicker picker_;
    Gizmo gizmo_;
    scene::OrbitCamera camera_{{0.0F, 0.5F, 0.0F}, 6.0F, radians(30.0F), radians(25.0F)};
};

} // namespace nf::editor
