// SPDX-License-Identifier: Apache-2.0
//
// The parts of the viewport for skeletons: what is drawn of them, and the mouse and keys.
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace nf::editor {
namespace {

using Mode = RigEditor::Mode;

float distance_to_line(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab{b.x - a.x, b.y - a.y};
    const Vec2 ap{p.x - a.x, p.y - a.y};
    const float size = ab.x * ab.x + ab.y * ab.y;
    const float t = size > 0.0F ? std::clamp((ap.x * ab.x + ap.y * ab.y) / size, 0.0F, 1.0F) : 0.0F;
    return std::hypot(ap.x - ab.x * t, ap.y - ab.y * t);
}

} // namespace

bool ViewportPanel::rig_tool_running() const {
    return joint_.has_value() || extending_ || rig_.painting();
}

void ViewportPanel::sync_rig(const Document& document) {
    rig_.sync(document);
    if (!rig_.object().valid() || rig_.mode() != Mode::Build) {
        joint_.reset();
        extending_ = false;
    }
    // Each way of working begins with the tool that it needs most.
    const std::pair now{rig_.object(), rig_.mode()};
    if (rigging && rig_.bound() && last_rig_ != now) {
        gizmo_.tool = rig_.mode() == Mode::Build ? Tool::Move : Tool::Rotate;
    }
    last_rig_ = now;
}

void ViewportPanel::frame_rig(const Document& document) {
    rig_.sync(document);
    const scene::Entity object = document.scene().find(rig_.object());
    const auto lines = object != scene::Entity{}
                           ? picker_.outline(document.scene(), object, camera_.position())
                           : std::vector<std::pair<Vec3, Vec3>>{};
    if (lines.empty()) {
        return;
    }
    const Vec3 centre = picker_.centre(document.scene(), object);
    float radius = 0.0F;
    for (const auto& [a, b] : lines) {
        radius = std::max({radius, length(a - centre), length(b - centre)});
    }
    camera_.set_target(centre);
    camera_.set_distance(radius * 1.15F / std::sin(scene::OrbitCamera::vertical_fov * 0.5F));
}

void ViewportPanel::rig_keys(Document& document) {
    if (extending_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            extending_ = false;
        }
        return;
    }
    if (ImGui::GetIO().KeyCtrl || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        return;
    }
    if (rig_.mode() == Mode::Build && ImGui::IsKeyPressed(ImGuiKey_E, false)) {
        if (rig_.bone().valid()) {
            extending_ = true;
        } else {
            tell(rig_.add_bone(document));
        }
    }
    if (rig_.mode() == Mode::Paint) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) {
            rig_.radius = std::max(rig_.radius / 1.15F, 5.0F);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) {
            rig_.radius = std::min(rig_.radius * 1.15F, 300.0F);
        }
    }
}

scene::EntityId ViewportPanel::bone_at(const scene::Scene& scene, Vec2 point) const {
    const ViewportMapping map = mapping();
    scene::EntityId found;
    float nearest = ui::px(9.0F);
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto& bone = scene.components(entity).bone;
        if (!bone) {
            return;
        }
        // While rigging, only those of the object in question.
        if (rigging && std::ranges::find(rig_.bones(), scene.id(entity)) == rig_.bones().end()) {
            return;
        }
        const auto from = map.to_screen(transform_point(world, {}));
        const auto to = map.to_screen(transform_point(world, {0.0F, bone->length, 0.0F}));
        if (from && to) {
            const float away = distance_to_line(point, *from, *to);
            if (away < nearest) {
                nearest = away;
                found = scene.id(entity);
            }
        }
    });
    return found;
}

Vec3 ViewportPanel::beside_camera(Vec3 place) const {
    const ViewportMapping map = mapping();
    const geometry::Ray ray = pointer().ray;
    const auto distance = geometry::intersect_plane(ray, place, map.view_direction);
    return distance ? ray.at(*distance) : place;
}

bool ViewportPanel::place_joints(Document& document) {
    const ImGuiIO& io = ImGui::GetIO();
    const ViewportMapping map = mapping();
    const Vec2 mouse{io.MousePos.x, io.MousePos.y};
    const bool clicked = ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const scene::Scene& scene = document.scene();
    if (extending_) {
        const scene::Entity bone = scene.find(rig_.bone());
        if (bone == scene::Entity{} || !scene.components(bone).bone) {
            extending_ = false;
            return false;
        }
        const Vec3 end = transform_point(scene.world_matrix(bone),
                                         {0.0F, scene.components(bone).bone->length, 0.0F});
        const Vec3 goal = beside_camera(end);
        const auto a = map.to_screen(end);
        const auto b = map.to_screen(goal);
        if (a && b) {
            ImGui::GetWindowDrawList()->AddLine({a->x, a->y}, {b->x, b->y},
                                                IM_COL32(255, 225, 90, 255), ui::px(3.0F));
        }
        if (clicked) {
            extending_ = false;
            tell(rig_.add_bone(document, goal));
            document.end_gesture();
        }
        return true;
    }
    if (joint_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            joint_.reset();
            document.cancel_gesture();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            joint_.reset();
            document.end_gesture();
        } else if (io.MouseDelta.x != 0.0F || io.MouseDelta.y != 0.0F) {
            // Only the part that the mouse has moved, so that nothing jumps at the first touch.
            const Vec3 to = beside_camera(joint_->place);
            tell(rig_.move_joint(document, *joint_, to + joint_offset_));
        }
        return true;
    }
    if (!clicked) {
        return false;
    }
    float nearest = ui::px(10.0F);
    for (const RigEditor::Joint& joint : rig_.joints(scene)) {
        const auto at = map.to_screen(joint.place);
        const float away = at ? std::hypot(at->x - mouse.x, at->y - mouse.y)
                              : std::numeric_limits<float>::infinity();
        if (away < nearest) {
            nearest = away;
            joint_ = joint;
        }
    }
    if (joint_) {
        joint_offset_ = joint_->place - beside_camera(joint_->place);
        // The bone that ends here is the one that somebody means, unless it is the other already.
        const auto& bones = joint_->end.empty() ? joint_->begin : joint_->end;
        if (std::ranges::find(joint_->begin, rig_.bone()) == joint_->begin.end()) {
            document.select(bones.front());
            rig_.sync(document);
        }
        document.end_gesture();
    }
    return joint_.has_value();
}

void ViewportPanel::paint_with_mouse(Document& document) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    const scene::Scene& scene = document.scene();
    const ViewportMapping map = mapping();
    if (rig_.painting() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        rig_.end_stroke();
        document.end_gesture();
    }
    if (!hovered && !rig_.painting()) {
        return;
    }
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (clicked && io.KeyAlt) {
        if (const auto bone = bone_at(scene, {io.MousePos.x, io.MousePos.y}); bone.valid()) {
            document.select(bone);
        }
        return;
    }
    const geometry::Ray ray = pointer().ray;
    const scene::Entity object = scene.find(rig_.object());
    const auto hit = clicked || rig_.painting() ? picker_.pick(scene, ray, object) : std::nullopt;
    if (clicked && hit) {
        using Brush = geometry::Brush::Mode;
        Brush mode = rig_.brush;
        if (io.KeyShift) {
            mode = Brush::Smooth;
        } else if (io.KeyCtrl) {
            mode = mode == Brush::Subtract ? Brush::Add : Brush::Subtract;
        }
        document.end_gesture();
        tell(rig_.begin_stroke(document, map, ray.at(hit->distance), mode));
    } else if (rig_.painting() && hit) {
        tell(rig_.stroke(document, map, ray.at(hit->distance)));
    }
    if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        ImDrawList& list = *ImGui::GetWindowDrawList();
        list.AddCircle(io.MousePos, rig_.radius, IM_COL32(0, 0, 0, 160), 48, ui::px(3.0F));
        list.AddCircle(io.MousePos, rig_.radius,
                       rig_.painting() ? IM_COL32(255, 225, 90, 255) : IM_COL32(255, 255, 255, 230),
                       48, ui::px(1.5F));
    }
}

void ViewportPanel::draw_bones(const Document& document) const {
    const scene::Scene& scene = document.scene();
    const ViewportMapping map = mapping();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const bool painting = rigging && rig_.mode() == Mode::Paint && rig_.object().valid();
    const auto own = [&](scene::EntityId id) {
        return std::ranges::find(rig_.bones(), id) != rig_.bones().end();
    };
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto& bone = scene.components(entity).bone;
        const scene::EntityId id = scene.id(entity);
        if (!bone || (!show_bones && !own(id)) || (!show_bones && !rig_.bone().valid())) {
            return;
        }
        const bool selected = document.is_selected(id) || (painting && rig_.bone() == id);
        const bool mine = own(id);
        // Two pyramids, thick near the beginning, so that one sees where the bone goes.
        const float thick = bone->length * 0.09F;
        const float low = bone->length * 0.14F;
        const std::array<Vec3, 6> corners{{{},
                                           {0.0F, bone->length, 0.0F},
                                           {thick, low, 0.0F},
                                           {0.0F, low, thick},
                                           {-thick, low, 0.0F},
                                           {0.0F, low, -thick}}};
        std::array<ImVec2, 6> at;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const auto place = map.to_screen(transform_point(world, corners.at(i)));
            if (!place) {
                return;
            }
            at.at(i) = {place->x, place->y};
        }
        const ImVec4 base = selected ? ui::colour::symbol : ImVec4{0.72F, 0.78F, 0.90F, 1.0F};
        const float strength = !mine ? 0.35F : painting && !selected ? 0.28F : 1.0F;
        const float line = ui::px(selected ? 2.0F : 1.3F);
        for (std::size_t side = 0; side < 4; ++side) {
            const std::size_t a = 2 + side;
            const std::size_t b = 2 + (side + 1) % 4;
            const float shade = side % 2 == 0 ? 1.0F : 0.78F;
            const ImU32 fill = ui::packed({base.x * shade, base.y * shade, base.z * shade,
                                           painting ? 0.0F : 0.30F * strength});
            for (const std::size_t end : {std::size_t{0}, std::size_t{1}}) {
                list.AddTriangleFilled(at.at(end), at.at(a), at.at(b), fill);
            }
        }
        const ImU32 edge = ui::packed({base.x, base.y, base.z, strength});
        for (std::size_t side = 0; side < 4; ++side) {
            const std::size_t a = 2 + side;
            list.AddLine(at[0], at.at(a), edge, line);
            list.AddLine(at[1], at.at(a), edge, line);
            list.AddLine(at.at(a), at.at(2 + (side + 1) % 4), edge, line);
        }
        if (rigging && mine && rig_.mode() == Mode::Build) {
            for (const ImVec2 end : {at[0], at[1]}) {
                const bool near = std::hypot(end.x - ImGui::GetIO().MousePos.x,
                                             end.y - ImGui::GetIO().MousePos.y) < ui::px(10.0F);
                list.AddCircleFilled(end, ui::px(near ? 6.5F : 4.5F), IM_COL32(12, 14, 20, 255));
                list.AddCircleFilled(end, ui::px(near ? 5.0F : 3.2F),
                                     near ? IM_COL32(255, 225, 90, 255) : edge);
            }
        }
    });
}

const char* ViewportPanel::rig_hint() const {
    if (extending_) {
        return "Click: the bone ends here    Esc: cancel";
    }
    if (joint_) {
        return "Esc: cancel";
    }
    if (!rig_.object().valid()) {
        return "Click a shape or a model to give it bones";
    }
    switch (rig_.mode()) {
    case Mode::Build:
        return rig_.bones().empty()
                   ? "Choose a skeleton on the left    Right drag: look around    Wheel: zoom"
                   : "Drag a joint: move it    Click a bone: select    E: add a bone    Del: "
                     "remove    Right drag: look around";
    case Mode::Pose:
        return "Click a bone, then drag the rings    K: keep the pose    Space: play    Right "
               "drag: look around";
    case Mode::Paint:
        return "Drag: paint    Ctrl: the opposite    Shift: smooth    [ ]: size    Alt + click: "
               "choose a bone";
    }
    return "";
}

} // namespace nf::editor
