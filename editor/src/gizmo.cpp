// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/gizmo.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;
using scene::Transform;

constexpr float pi = std::numbers::pi_v<float>;
constexpr float grab_distance = 9.0F; ///< In pixels.

constexpr std::array single_axes{Gizmo::Handle::X, Gizmo::Handle::Y, Gizmo::Handle::Z};
constexpr std::array planes{Gizmo::Handle::YZ, Gizmo::Handle::ZX, Gizmo::Handle::XY};

float dot2(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
Vec2 minus(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
float length2(Vec2 v) { return std::sqrt(dot2(v, v)); }

float distance_to_segment(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab = minus(b, a);
    const Vec2 ap = minus(p, a);
    const float squared = dot2(ab, ab);
    const float t = squared > 0.0F ? std::clamp(dot2(ap, ab) / squared, 0.0F, 1.0F) : 0.0F;
    return length2(minus(ap, {ab.x * t, ab.y * t}));
}

/// For convex areas.
bool is_inside(Vec2 p, const std::vector<Vec2>& area) {
    bool left = false;
    bool right = false;
    for (std::size_t i = 0; i < area.size(); ++i) {
        const Vec2 edge = minus(area[(i + 1) % area.size()], area[i]);
        const Vec2 to_point = minus(p, area[i]);
        const float side = edge.x * to_point.y - edge.y * to_point.x;
        left |= side > 0.0F;
        right |= side < 0.0F;
    }
    return left != right;
}

float snapped(float value, float step) { return std::round(value / step) * step; }

Vec3 column(const Mat4& m, std::size_t c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }

/// Two directions that are perpendicular to this one and to each other.
std::pair<Vec3, Vec3> perpendicular(Vec3 axis) {
    const Vec3 helper = std::abs(axis.y) < 0.9F ? Vec3{0.0F, 1.0F, 0.0F} : Vec3{1.0F, 0.0F, 0.0F};
    const Vec3 u = normalise(cross(helper, axis));
    return {u, cross(axis, u)};
}

} // namespace

std::optional<Vec2> ViewportMapping::to_screen(Vec3 point) const {
    const Vec4 clip = view_projection * Vec4{point.x, point.y, point.z, 1.0F};
    if (clip.w < 1e-3F) {
        return std::nullopt;
    }
    return Vec2{corner.x + (clip.x / clip.w + 1.0F) * 0.5F * size.x,
                corner.y + (clip.y / clip.w + 1.0F) * 0.5F * size.y};
}

float ViewportMapping::metres_per_pixel(Vec3 point) const {
    const float depth = std::max(dot(point - eye, view_direction), 1e-3F);
    return 2.0F * depth * std::tan(vertical_fov * 0.5F) / size.y;
}

void Gizmo::update(const Document& document, const ViewportMapping& mapping) {
    const Entity entity = document.scene().find(document.selection());
    if (entity == Entity{}) {
        mapping_ = mapping;
        parts_.clear();
        visible_ = false;
        return;
    }
    const Mat4 world = document.scene().world_matrix(entity);
    update(world, column(world, 3), mapping);
}

void Gizmo::update(const Mat4& world, Vec3 middle, const ViewportMapping& mapping) {
    mapping_ = mapping;
    parts_.clear();
    visible_ = tool != Tool::Select;
    if (!visible_) {
        return;
    }
    centre_ = middle;
    // During a drag the handles keep their directions, since these define the drag.
    if (!dragging()) {
        frame_ = {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
        // Scaling along the world's axes would shear a turned object, which a Transform
        // cannot express. So the scale tool always uses the object's own axes.
        const auto transform = scene::decompose(world);
        if ((axes == Axes::Local || tool == Tool::Scale) && transform) {
            const Mat4 turn = rotation(transform->rotation);
            frame_ = {column(turn, 0), column(turn, 1), column(turn, 2)};
        }
    }
    const auto centre = mapping_.to_screen(centre_);
    if (!centre) {
        visible_ = false;
        return;
    }
    const float scale = mapping_.metres_per_pixel(centre_) * size;
    const Vec3 to_eye = normalise(mapping_.eye - centre_);

    if (tool == Tool::Rotate) {
        for (const Handle handle : single_axes) {
            const auto [u, v] = perpendicular(axis(handle));
            // Only the half that faces the viewer, unless one looks along the axis.
            const bool whole = std::abs(dot(axis(handle), to_eye)) > 0.98F;
            Part part{handle, {}, false, false, false};
            constexpr int steps = 64;
            // Start at a place on the far side, so that the near half is one line.
            int first = 0;
            for (int i = 0; i < steps && !whole; ++i) {
                const float angle = 2.0F * pi * static_cast<float>(i) / steps;
                const float before = 2.0F * pi * static_cast<float>(i - 1) / steps;
                if (dot(u * std::cos(angle) + v * std::sin(angle), to_eye) >= 0.0F &&
                    dot(u * std::cos(before) + v * std::sin(before), to_eye) < 0.0F) {
                    first = i;
                }
            }
            for (int i = first; i <= first + steps; ++i) {
                const float angle = 2.0F * pi * static_cast<float>(i) / steps;
                const Vec3 direction = u * std::cos(angle) + v * std::sin(angle);
                if (!whole && dot(direction, to_eye) < 0.0F) {
                    break;
                }
                if (const auto p = mapping_.to_screen(centre_ + direction * scale)) {
                    part.points.push_back(*p);
                }
            }
            parts_.push_back(std::move(part));
        }
        return;
    }

    for (const Handle handle : single_axes) {
        const auto end = mapping_.to_screen(centre_ + axis(handle) * scale);
        // An axis that points at the viewer is too short to drag sensibly.
        if (end && length2(minus(*end, *centre)) > size * 0.15F) {
            parts_.push_back(
                {handle, {*centre, *end}, false, tool == Tool::Move, tool == Tool::Scale});
        }
    }
    if (tool == Tool::Move) {
        for (const Handle handle : planes) {
            if (std::abs(dot(plane_normal(handle), to_eye)) < 0.15F) {
                continue; // Almost edge-on.
            }
            const std::size_t normal = static_cast<std::size_t>(handle) - 4;
            const Vec3 u = frame_[(normal + 1) % 3] * scale;
            const Vec3 v = frame_[(normal + 2) % 3] * scale;
            Part part{handle, {}, true, false, false};
            for (const auto& [a, b] :
                 {std::pair{0.25F, 0.25F}, {0.5F, 0.25F}, {0.5F, 0.5F}, {0.25F, 0.5F}}) {
                if (const auto p = mapping_.to_screen(centre_ + u * a + v * b)) {
                    part.points.push_back(*p);
                }
            }
            if (part.points.size() == 4) {
                parts_.push_back(std::move(part));
            }
        }
    } else {
        const float half = size * 0.09F;
        const Vec2 c = *centre;
        parts_.push_back({Handle::All,
                          {{c.x - half, c.y - half},
                           {c.x + half, c.y - half},
                           {c.x + half, c.y + half},
                           {c.x - half, c.y + half}},
                          true,
                          false,
                          false});
    }
}

Gizmo::Handle Gizmo::handle_at(Vec2 position) const {
    if (!visible_) {
        return Handle::None;
    }
    // Areas first. They are small, and lie between the lines.
    for (const Part& part : parts_) {
        if (part.filled && is_inside(position, part.points)) {
            return part.handle;
        }
    }
    Handle best = Handle::None;
    float best_distance = grab_distance;
    for (const Part& part : parts_) {
        for (std::size_t i = 0; !part.filled && i + 1 < part.points.size(); ++i) {
            const float distance =
                distance_to_segment(position, part.points[i], part.points[i + 1]);
            if (distance < best_distance) {
                best = part.handle;
                best_distance = distance;
            }
        }
    }
    return best;
}

bool Gizmo::begin(const Document& document, Handle handle, const Pointer& pointer) {
    if (handle == Handle::None || !visible_) {
        return false;
    }
    starts_.clear();
    const scene::Scene& scene = document.scene();
    for (const EntityId id : document.selected_roots()) {
        const Entity entity = scene.find(id);
        const Entity parent = scene.parent(entity);
        const Mat4 parent_world = parent == Entity{} ? Mat4{} : scene.world_matrix(parent);
        // Below a parent that is scaled to zero there is nowhere to move to.
        if (const auto inverse = affine_inverse(parent_world)) {
            starts_.push_back({id, scene.local(entity), parent_world, *inverse});
        }
    }
    return !starts_.empty() && begin(handle, pointer);
}

bool Gizmo::begin(Handle handle, const Pointer& pointer) {
    if (handle == Handle::None || !visible_) {
        return false;
    }
    start_pointer_ = pointer;
    start_centre_ = centre_;
    start_size_ = mapping_.metres_per_pixel(centre_) * size;
    handle_ = handle;
    return true;
}

std::optional<Vec3> Gizmo::moved_by(const Pointer& pointer, bool snap) const {
    if (handle_ <= Handle::Z) {
        const Vec3 direction = axis(handle_);
        const auto from = geometry::closest_on_line(start_pointer_.ray, start_centre_, direction);
        const auto to = geometry::closest_on_line(pointer.ray, start_centre_, direction);
        if (!from || !to) {
            return std::nullopt;
        }
        const float distance = *to - *from;
        return direction * (snap ? snapped(distance, move_step) : distance);
    }
    const Vec3 normal = plane_normal(handle_);
    const auto from = geometry::intersect_plane(start_pointer_.ray, start_centre_, normal);
    const auto to = geometry::intersect_plane(pointer.ray, start_centre_, normal);
    if (!from || !to) {
        return std::nullopt;
    }
    const Vec3 offset = pointer.ray.at(*to) - start_pointer_.ray.at(*from);
    const std::size_t n = static_cast<std::size_t>(handle_) - 4;
    const Vec3 u = frame_[(n + 1) % 3];
    const Vec3 v = frame_[(n + 2) % 3];
    float along_u = dot(offset, u);
    float along_v = dot(offset, v);
    if (snap) {
        along_u = snapped(along_u, move_step);
        along_v = snapped(along_v, move_step);
    }
    return u * along_u + v * along_v;
}

std::optional<float> Gizmo::turned_by(const Pointer& pointer, bool snap) const {
    const Vec3 a = axis(handle_);
    float angle = 0.0F;
    if (std::abs(dot(a, start_pointer_.ray.direction)) > 0.2F) {
        // Follow the pointer around the ring.
        const auto from = geometry::intersect_plane(start_pointer_.ray, start_centre_, a);
        const auto to = geometry::intersect_plane(pointer.ray, start_centre_, a);
        if (!from || !to) {
            return std::nullopt;
        }
        const Vec3 p = start_pointer_.ray.at(*from) - start_centre_;
        const Vec3 q = pointer.ray.at(*to) - start_centre_;
        angle = std::atan2(dot(a, cross(p, q)), dot(p, q));
    } else {
        // The ring is seen from its edge and looks like a line. Then dragging along that
        // line rolls the object.
        const geometry::Ray& ray = start_pointer_.ray;
        const Vec3 nearest = ray.at(dot(start_centre_ - ray.origin, ray.direction));
        const Vec3 towards_eye = ray.direction * -start_size_;
        Vec3 radius = nearest - start_centre_ + towards_eye;
        radius = radius - a * dot(radius, a);
        if (length(radius) < 1e-6F) {
            return std::nullopt;
        }
        radius = normalise(radius);
        const Vec3 tangent = cross(a, radius);
        const Vec3 touch = start_centre_ + radius * start_size_;
        const auto from = geometry::closest_on_line(ray, touch, tangent);
        const auto to = geometry::closest_on_line(pointer.ray, touch, tangent);
        if (!from || !to) {
            return std::nullopt;
        }
        angle = (*to - *from) / start_size_;
    }
    return snap ? snapped(angle, rotate_step) : angle;
}

std::optional<Vec3> Gizmo::scaled_by(const Pointer& pointer, bool snap) const {
    float factor = 1.0F;
    if (handle_ == Handle::All) {
        // To the right or up makes it larger.
        const Vec2 offset = minus(pointer.position, start_pointer_.position);
        factor += (offset.x - offset.y) / size;
    } else {
        const Vec3 direction = axis(handle_);
        const auto from = geometry::closest_on_line(start_pointer_.ray, start_centre_, direction);
        const auto to = geometry::closest_on_line(pointer.ray, start_centre_, direction);
        if (!from || !to) {
            return std::nullopt;
        }
        factor += (*to - *from) / start_size_;
    }
    // Never to zero or beyond: nobody means to, and the object would be hard to get back.
    factor = std::max(snap ? snapped(factor, scale_step) : factor, snap ? scale_step : 0.01F);
    switch (handle_) {
    case Handle::X:
        return Vec3{factor, 1.0F, 1.0F};
    case Handle::Y:
        return Vec3{1.0F, factor, 1.0F};
    case Handle::Z:
        return Vec3{1.0F, 1.0F, factor};
    default:
        return Vec3{factor, factor, factor};
    }
}

std::optional<Mat4> Gizmo::drag_matrix(const Pointer& pointer, bool snap) const {
    const auto about_centre = [this](const Mat4& change) {
        return translation(start_centre_) * change * translation(-start_centre_);
    };
    if (tool == Tool::Move) {
        const auto offset = moved_by(pointer, snap);
        return offset ? std::optional(translation(*offset)) : std::nullopt;
    }
    if (tool == Tool::Rotate) {
        const auto angle = turned_by(pointer, snap);
        return angle ? std::optional(about_centre(rotation(axis(handle_), *angle))) : std::nullopt;
    }
    const auto factors = tool == Tool::Scale ? scaled_by(pointer, snap) : std::nullopt;
    if (!factors) {
        return std::nullopt;
    }
    Mat4 frame;
    for (std::size_t i = 0; i < 3; ++i) {
        frame.at(0, i) = frame_.at(i).x;
        frame.at(1, i) = frame_.at(i).y;
        frame.at(2, i) = frame_.at(i).z;
    }
    const auto back = affine_inverse(frame);
    return back ? std::optional(about_centre(frame * scaling(*factors) * *back)) : std::nullopt;
}

std::vector<std::pair<EntityId, Transform>> Gizmo::drag(const Pointer& pointer, bool snap) const {
    std::vector<std::pair<EntityId, Transform>> result;
    if (tool == Tool::Move) {
        const auto offset = moved_by(pointer, snap);
        for (std::size_t i = 0; offset && i < starts_.size(); ++i) {
            Transform t = starts_[i].local;
            t.position = t.position + transform_direction(starts_[i].parent_inverse, *offset);
            result.emplace_back(starts_[i].id, t);
        }
    } else if (tool == Tool::Rotate) {
        const auto angle = turned_by(pointer, snap);
        for (std::size_t i = 0; angle && i < starts_.size(); ++i) {
            const Start& start = starts_[i];
            const Mat4 turn = rotation(axis(handle_), *angle);
            Transform t = start.local;
            const Vec3 offset = transform_point(start.parent, t.position) - start_centre_;
            if (length(offset) > start_size_ * 1e-4F) {
                t.position = transform_point(start.parent_inverse,
                                             start_centre_ + transform_direction(turn, offset));
            }
            // The turn as the parent sees it, which may itself be turned or mirrored.
            Mat4 local_turn = start.parent_inverse * turn * start.parent * rotation(t.rotation);
            for (std::size_t row = 0; row < 3; ++row) {
                local_turn.at(row, 3) = 0.0F;
            }
            if (const auto turned = scene::decompose(local_turn)) {
                t.rotation = turned->rotation;
                result.emplace_back(start.id, t);
            }
        }
    } else if (tool == Tool::Scale) {
        const auto factors = scaled_by(pointer, snap);
        for (std::size_t i = 0; factors && i < starts_.size(); ++i) {
            Transform t = starts_[i].local;
            t.scale = {t.scale.x * factors->x, t.scale.y * factors->y, t.scale.z * factors->z};
            result.emplace_back(starts_[i].id, t);
        }
    }
    return result;
}

} // namespace nf::editor
