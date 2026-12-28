// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"
#include "panels/panels.hpp"

#include <imgui.h>

#include <cmath>
#include <vector>

namespace nf::editor {

ViewportPanel::~ViewportPanel() {
    if (texture_ != ray::TextureHandle{}) {
        (void)renderer_.destroy_texture(texture_);
    }
}

Status ViewportPanel::draw(Document& document) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    shown_ = ImGui::Begin("Viewport");
    ImGui::PopStyleVar();
    focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    Status status;
    const ImVec2 available = ImGui::GetContentRegionAvail();
    if (available.x < 1.0F || available.y < 1.0F) {
        shown_ = false;
    }
    if (shown_) {
        const ray::Extent wanted{static_cast<std::uint32_t>(available.x),
                                 static_cast<std::uint32_t>(available.y)};
        if (wanted != extent_ || texture_ == ray::TextureHandle{}) {
            const auto created = renderer_.create_render_texture(wanted);
            if (created) {
                if (texture_ != ray::TextureHandle{}) {
                    status = renderer_.destroy_texture(texture_);
                }
                texture_ = created.value();
                extent_ = wanted;
            } else {
                status = created.error();
                shown_ = false;
            }
        }
    }
    if (shown_) {
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        corner_ = {corner.x, corner.y};
        const ImVec2 size{static_cast<float>(extent_.width), static_cast<float>(extent_.height)};
        ImGui::Image(ImTextureRef(ImGuiLayer::texture_id(texture_)), size);
        // An invisible button keeps a drag going when the mouse leaves the panel.
        ImGui::SetCursorScreenPos(corner);
        ImGui::SetNextItemAllowOverlap(); // For the toolbar.
        ImGui::InvisibleButton("view", size,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonRight |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        move_camera(size.y);
        use_mouse(document);
        draw_overlay(document);
        draw_toolbar();
    }
    ImGui::End();
    return status;
}

void ViewportPanel::move_camera(float height) {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0F) {
        camera_.zoom(io.MouseWheel);
    }
    if (!ImGui::IsItemActive()) {
        return;
    }
    const float right = io.MouseDelta.x / height;
    const float down = io.MouseDelta.y / height;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
        (ImGui::IsMouseDown(ImGuiMouseButton_Right) && io.KeyShift)) {
        camera_.pan(right, down);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        // The full height of the panel turns by half a circle.
        camera_.orbit(-right * radians(180.0F), down * radians(180.0F));
    }
}

ViewportMapping ViewportPanel::mapping() const {
    const Vec2 size{static_cast<float>(extent_.width), static_cast<float>(extent_.height)};
    const float aspect = size.x / size.y;
    return {camera_.view_projection(aspect),
            camera_.position(),
            camera_.ray_direction(0.0F, 0.0F, aspect),
            scene::OrbitCamera::vertical_fov,
            corner_,
            size};
}

Pointer ViewportPanel::pointer() const {
    const ViewportMapping map = mapping();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float x = (mouse.x - map.corner.x) / map.size.x * 2.0F - 1.0F;
    const float y = (mouse.y - map.corner.y) / map.size.y * 2.0F - 1.0F;
    return {{mouse.x, mouse.y}, {map.eye, camera_.ray_direction(x, y, map.size.x / map.size.y)}};
}

void ViewportPanel::use_mouse(Document& document) {
    const ImGuiIO& io = ImGui::GetIO();
    gizmo_.update(document, mapping());

    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Gizmo::Handle handle = gizmo_.handle_at({io.MousePos.x, io.MousePos.y});
        if (handle != Gizmo::Handle::None) {
            (void)gizmo_.begin(document, handle, pointer());
        } else {
            const auto hit = picker_.pick(document.scene(), pointer().ray);
            const scene::EntityId id = hit ? document.scene().id(hit->entity) : scene::EntityId{};
            if (!io.KeyCtrl && !io.KeyShift) {
                document.select(id);
            } else if (hit) {
                document.toggle_selected(id);
            }
        }
    }
    if (gizmo_.dragging()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            gizmo_.end();
            document.cancel_gesture();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            gizmo_.end();
        } else if (const auto changes = gizmo_.drag(pointer(), io.KeyCtrl); !changes.empty()) {
            const char* verb = gizmo_.tool == Tool::Rotate  ? "Rotate"
                               : gizmo_.tool == Tool::Scale ? "Scale"
                                                            : "Move";
            report(document.set_transforms(changes, verb));
        }
    }
    gizmo_.update(document, mapping()); // The selection or its place may have changed.
}

void ViewportPanel::draw_overlay(const Document& document) const {
    const ViewportMapping map = mapping();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const auto to_imgui = [](Vec2 v) { return ImVec2{v.x, v.y}; };
    const float unit = ImGui::GetFontSize() / 16.0F; // Follows the interface scale.

    for (const scene::EntityId id : document.selected()) {
        const scene::Entity entity = document.scene().find(id);
        const ImU32 colour =
            id == document.selection() ? IM_COL32(255, 170, 60, 255) : IM_COL32(255, 170, 60, 150);
        for (const auto& [a, b] : picker_.outline(document.scene(), entity, map.eye)) {
            const auto from = map.to_screen(a);
            const auto to = map.to_screen(b);
            if (from && to) {
                list.AddLine(to_imgui(*from), to_imgui(*to), colour, 2.0F * unit);
            }
        }
    }

    const Gizmo::Handle active =
        gizmo_.dragging() ? gizmo_.dragged_handle()
        : ImGui::IsItemHovered()
            ? gizmo_.handle_at({ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y})
            : Gizmo::Handle::None;
    if (gizmo_.visible()) {
        for (const Gizmo::Part& part : gizmo_.parts()) {
            const bool highlighted = part.handle == active;
            const auto shade = [&](int alpha) -> ImU32 {
                using Handle = Gizmo::Handle;
                if (highlighted) {
                    return IM_COL32(255, 225, 90, alpha);
                }
                switch (part.handle) {
                case Handle::X:
                case Handle::YZ:
                    return IM_COL32(235, 75, 75, alpha);
                case Handle::Y:
                case Handle::ZX:
                    return IM_COL32(110, 205, 75, alpha);
                case Handle::Z:
                case Handle::XY:
                    return IM_COL32(80, 140, 255, alpha);
                default:
                    return IM_COL32(225, 225, 225, alpha);
                }
            };
            std::vector<ImVec2> points;
            for (const Vec2 p : part.points) {
                points.push_back(to_imgui(p));
            }
            const int count = static_cast<int>(points.size());
            if (part.filled) {
                list.AddConvexPolyFilled(points.data(), count, shade(highlighted ? 200 : 110));
            } else if (count >= 2) {
                list.AddPolyline(points.data(), count, shade(255), 3.0F * unit);
            }
            if (count >= 2 && (part.arrow || part.block)) {
                const ImVec2 end = points.back();
                const Vec2 along{end.x - points.front().x, end.y - points.front().y};
                const float length = std::sqrt(along.x * along.x + along.y * along.y);
                const ImVec2 d{along.x / length * 6.0F * unit, along.y / length * 6.0F * unit};
                if (part.arrow) {
                    list.AddTriangleFilled({end.x + d.x * 2.0F, end.y + d.y * 2.0F},
                                           {end.x - d.y, end.y + d.x}, {end.x + d.y, end.y - d.x},
                                           shade(255));
                } else {
                    const float half = 5.0F * unit;
                    list.AddRectFilled({end.x - half, end.y - half}, {end.x + half, end.y + half},
                                       shade(255));
                }
            }
        }
    }

    const float margin = ImGui::GetStyle().WindowPadding.x;
    const char* hint = gizmo_.dragging()
                           ? "Ctrl: snap    Esc: cancel"
                           : "Click: select    Ctrl+click: add    Right drag: orbit    "
                             "Shift+right drag: pan    Wheel: zoom    F: focus";
    list.AddText(
        {map.corner.x + margin, map.corner.y + map.size.y - ImGui::GetTextLineHeight() - margin},
        ImGui::GetColorU32(ImGuiCol_Text, 0.6F), hint);
}

void ViewportPanel::draw_toolbar() {
    const float margin = ImGui::GetStyle().WindowPadding.x;
    ImGui::SetCursorScreenPos({corner_.x + margin, corner_.y + margin});
    const auto button = [](const char* label, bool active, const char* help) {
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        const bool pressed = ImGui::Button(label);
        if (active) {
            ImGui::PopStyleColor();
        }
        ImGui::SetItemTooltip("%s", help);
        ImGui::SameLine();
        return pressed;
    };
    if (button("Select", gizmo_.tool == Tool::Select, "Select only (Q)")) {
        set_tool(Tool::Select);
    }
    if (button("Move", gizmo_.tool == Tool::Move, "Move (W)")) {
        set_tool(Tool::Move);
    }
    if (button("Rotate", gizmo_.tool == Tool::Rotate, "Rotate (E)")) {
        set_tool(Tool::Rotate);
    }
    if (button("Scale", gizmo_.tool == Tool::Scale,
               "Scale (R). Always along the object's own axes")) {
        set_tool(Tool::Scale);
    }
    const bool local = gizmo_.axes == Axes::Local;
    if (button(local ? "Local axes###axes" : "World axes###axes", false,
               "Whether the handles follow the world or the object")) {
        gizmo_.axes = local ? Axes::World : Axes::Local;
    }
    if (button("Grid", show_grid, "Show the ground grid")) {
        show_grid = !show_grid;
    }
    ImGui::NewLine();
}

void ViewportPanel::focus_on(const Document& document, scene::EntityId id) {
    const scene::Entity entity = document.scene().find(id);
    if (entity != scene::Entity{}) {
        camera_.set_target(transform_point(document.scene().world_matrix(entity), {}));
    }
}

std::optional<ray::OffscreenView> ViewportPanel::view(std::span<const ray::DrawItem> draws) const {
    if (!shown_) {
        return std::nullopt;
    }
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    ray::OffscreenView view{
        texture_, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), draws};
    if (show_grid) {
        view.grid_eye = camera_.position();
    }
    return view;
}

} // namespace nf::editor
