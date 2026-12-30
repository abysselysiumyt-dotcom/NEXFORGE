// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"
#include "nexforge/geometry/ray.hpp"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace nf::editor {

enum class Tool { Select, Move, Rotate, Scale };
enum class Axes { World, Local };

/// Converts between the world and the pixels of the viewport.
struct ViewportMapping {
    Mat4 view_projection;
    Vec3 eye;
    Vec3 view_direction; ///< Length 1.
    float vertical_fov = 1.0F;
    Vec2 corner; ///< Top left of the viewport, in pixels.
    Vec2 size;

    /// Nothing for points behind the camera.
    [[nodiscard]] std::optional<Vec2> to_screen(Vec3 point) const;
    /// How many metres one pixel is wide at the distance of this point.
    [[nodiscard]] float metres_per_pixel(Vec3 point) const;
};

/// What the user points at.
struct Pointer {
    Vec2 position; ///< In pixels.
    geometry::Ray ray;
};

/// The coloured handles for moving, turning and scaling the selection.
///
/// It has no interface code, so tests can drag its handles without a window.
class Gizmo {
  public:
    enum class Handle { None, X, Y, Z, YZ, ZX, XY, All };

    /// A line or, if closed, a filled area to draw, in pixels.
    struct Part {
        Handle handle = Handle::None;
        std::vector<Vec2> points;
        bool filled = false;
        bool arrow = false; ///< Ends in an arrow head.
        bool block = false; ///< Ends in a small square.
    };

    Tool tool = Tool::Move;
    Axes axes = Axes::World;
    /// The size of the handles on the screen, in pixels.
    float size = 90.0F;

    /// Works out where the handles are. Call in every frame, before anything below.
    void update(const Document& document, const ViewportMapping& mapping);
    /// The same for a place of any kind, such as a part of a mesh. `world` gives the local axes.
    void update(const Mat4& world, Vec3 centre, const ViewportMapping& mapping);
    /// Nothing is selected, or the tool has no handles.
    [[nodiscard]] bool visible() const { return visible_; }
    [[nodiscard]] const std::vector<Part>& parts() const { return parts_; }

    /// The handle at this place. None while the handles are not visible.
    [[nodiscard]] Handle handle_at(Vec2 position) const;

    /// Starts dragging a handle. Returns whether that is possible.
    bool begin(const Document& document, Handle handle, const Pointer& pointer);
    [[nodiscard]] bool dragging() const { return handle_ != Handle::None; }
    [[nodiscard]] Handle dragged_handle() const { return handle_; }
    /// The transforms that the entities should have now. Always worked out from the start
    /// of the drag, so that errors do not add up. Empty if the pointer is somewhere
    /// useless, such as at the horizon.
    [[nodiscard]] std::vector<std::pair<scene::EntityId, scene::Transform>>
    drag(const Pointer& pointer, bool snap) const;
    /// Starts dragging handles that were put at a place.
    bool begin(Handle handle, const Pointer& pointer);
    /// How far the drag moves, turns or stretches everything, in world space.
    [[nodiscard]] std::optional<Mat4> drag_matrix(const Pointer& pointer, bool snap) const;
    void end() { handle_ = Handle::None; }

    /// Steps that are used while snapping.
    static constexpr float move_step = 0.5F;
    static constexpr float rotate_step = radians(15.0F);
    static constexpr float scale_step = 0.1F;

  private:
    struct Start {
        scene::EntityId id;
        scene::Transform local;
        Mat4 parent;         ///< Parent to world space.
        Mat4 parent_inverse; ///< World to parent space.
    };

    [[nodiscard]] Vec3 axis(Handle handle) const {
        return frame_[static_cast<std::size_t>(handle) - 1];
    }
    /// The normal of a plane handle.
    [[nodiscard]] Vec3 plane_normal(Handle handle) const {
        return frame_[static_cast<std::size_t>(handle) - 4];
    }
    [[nodiscard]] std::optional<Vec3> moved_by(const Pointer& pointer, bool snap) const;
    [[nodiscard]] std::optional<float> turned_by(const Pointer& pointer, bool snap) const;
    [[nodiscard]] std::optional<Vec3> scaled_by(const Pointer& pointer, bool snap) const;

    bool visible_ = false;
    ViewportMapping mapping_;
    Vec3 centre_;
    std::array<Vec3, 3> frame_; ///< The directions of the X, Y and Z handles.
    std::vector<Part> parts_;

    Handle handle_ = Handle::None;
    Pointer start_pointer_;
    Vec3 start_centre_;
    float start_size_ = 1.0F; ///< Of the handles, in metres.
    std::vector<Start> starts_;
};

} // namespace nf::editor
