// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "panels/panels.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace nf::editor {

ViewportPanel::~ViewportPanel() {
    if (texture_ != ray::TextureHandle{}) {
        (void)renderer_.destroy_texture(texture_);
    }
}

Status ViewportPanel::draw(Document& document, bool playing) {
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
        if (playing) {
            // Nobody should wonder later why changes are gone.
            ImGui::GetWindowDrawList()->AddRect(corner, {corner.x + size.x, corner.y + size.y},
                                                IM_COL32(110, 205, 75, 255), 0.0F,
                                                ImGui::GetFontSize() / 5.0F);
        } else {
            accept_drop(document.scene());
            use_mouse(document);
            draw_overlay(document);
            draw_toolbar();
        }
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
        (ImGui::IsMouseDown(ImGuiMouseButton_Right) && io.KeyShift && !flying_)) {
        camera_.pan(right, down);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        // The full height of the panel turns by half a circle.
        const float yaw = -right * radians(180.0F);
        const float pitch = down * radians(180.0F);
        if (flying_) {
            camera_.look(yaw, pitch); // Turn the head instead of circling around something.
        } else {
            camera_.orbit(yaw, pitch);
        }
    }
}

void ViewportPanel::fly(bool allowed) {
    const auto axis = [](ImGuiKey positive, ImGuiKey negative) {
        return (ImGui::IsKeyDown(positive) ? 1.0F : 0.0F) -
               (ImGui::IsKeyDown(negative) ? 1.0F : 0.0F);
    };
    const ImGuiIO& io = ImGui::GetIO();
    // With Ctrl these keys are shortcuts, such as Ctrl+S for saving.
    allowed = allowed && shown_ && !io.KeyCtrl && !io.KeyAlt && !gizmo_.dragging();
    const Vec3 direction = allowed
                               ? Vec3{axis(ImGuiKey_D, ImGuiKey_A), axis(ImGuiKey_E, ImGuiKey_Q),
                                      axis(ImGuiKey_W, ImGuiKey_S)}
                               : Vec3{};
    flying_ = direction != Vec3{};
    if (!flying_) {
        return;
    }
    // Faster when far away, so that it feels the same in small and in large scenes.
    float speed = std::clamp(camera_.distance(), 1.0F, 200.0F);
    if (io.KeyShift) {
        speed *= 4.0F;
    }
    // The first frame after a pause would otherwise jump.
    const float step = speed * std::min(io.DeltaTime, 0.05F);
    const Vec3 move = normalise(direction) * step;
    camera_.fly(move.x, move.y, move.z);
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
            // The symbols of lights are in front of everything.
            scene::EntityId id = light_at(document.scene(), {io.MousePos.x, io.MousePos.y});
            if (!id.valid()) {
                const auto hit = picker_.pick(document.scene(), pointer().ray);
                id = hit ? document.scene().id(hit->entity) : scene::EntityId{};
            }
            if (!io.KeyCtrl && !io.KeyShift) {
                document.select(id);
            } else if (id.valid()) {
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

void ViewportPanel::accept_drop(const scene::Scene& scene) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(model_payload)) {
        const std::string_view file(static_cast<const char*>(payload->Data),
                                    static_cast<std::size_t>(payload->DataSize));
        drop_ = Drop{path_from_utf8(file), place_at(scene, pointer().ray)};
    }
    ImGui::EndDragDropTarget();
}

Vec3 ViewportPanel::place_at(const scene::Scene& scene, const geometry::Ray& ray) const {
    if (const auto hit = picker_.pick(scene, ray)) {
        return ray.at(hit->distance);
    }
    // Not at the horizon, where nobody would find it again.
    const auto ground = geometry::intersect_plane(ray, {}, {0.0F, 1.0F, 0.0F});
    return ray.at(ground && *ground < 10.0F * camera_.distance() ? *ground : camera_.distance());
}

Vec3 ViewportPanel::middle(const scene::Scene& scene) const {
    return place_at(scene, {camera_.position(), camera_.ray_direction(0.0F, 0.0F, 1.0F)});
}

scene::EntityId ViewportPanel::light_at(const scene::Scene& scene, Vec2 point) const {
    const ViewportMapping map = mapping();
    const float radius = ImGui::GetFontSize() * 0.7F;
    scene::EntityId found;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto place = scene.components(entity).light
                               ? map.to_screen(transform_point(world, {}))
                               : std::nullopt;
        if (place && std::hypot(place->x - point.x, place->y - point.y) <= radius) {
            found = scene.id(entity);
        }
    });
    return found;
}

void ViewportPanel::draw_lights(const Document& document) const {
    const ViewportMapping map = mapping();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float unit = ImGui::GetFontSize() / 16.0F;
    document.scene().visit([&](scene::Entity entity, const Mat4& world) {
        const auto& light = document.scene().components(entity).light;
        const Vec3 position = transform_point(world, {});
        const auto place = light ? map.to_screen(position) : std::nullopt;
        if (!place) {
            return;
        }
        const bool selected = document.is_selected(document.scene().id(entity));
        const ImU32 colour = selected ? IM_COL32(255, 170, 60, 255) : IM_COL32(255, 235, 160, 230);
        const ImVec2 centre{place->x, place->y};
        list.AddCircleFilled(centre, 5.0F * unit, colour);
        for (int ray = 0; ray < 8; ++ray) {
            const float angle = static_cast<float>(ray) * radians(45.0F);
            const float x = std::cos(angle) * unit;
            const float y = std::sin(angle) * unit;
            list.AddLine({centre.x + x * 7.5F, centre.y + y * 7.5F},
                         {centre.x + x * 11.0F, centre.y + y * 11.0F}, colour, 2.0F * unit);
        }
        if (selected && light->type == scene::LightComponent::Type::Directional) {
            const float length = 60.0F * unit * map.metres_per_pixel(position);
            if (const auto end = map.to_screen(position + light_direction(world) * length)) {
                list.AddLine(centre, {end->x, end->y}, colour, 2.0F * unit);
            }
        }
    });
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

    draw_lights(document);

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
                           : "WASD, Q, E: move (Shift: faster)    Right drag: look around    "
                             "Wheel: zoom    F: focus    Click: select";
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
    if (button("Select  1", gizmo_.tool == Tool::Select, "Select only. Key: 1")) {
        set_tool(Tool::Select);
    }
    if (button("Move  2", gizmo_.tool == Tool::Move, "Move. Key: 2")) {
        set_tool(Tool::Move);
    }
    if (button("Rotate  3", gizmo_.tool == Tool::Rotate, "Rotate. Key: 3")) {
        set_tool(Tool::Rotate);
    }
    if (button("Scale  4", gizmo_.tool == Tool::Scale,
               "Scale, always along the object's own axes. Key: 4")) {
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
        camera_.set_target(picker_.centre(document.scene(), entity));
    }
}

std::optional<ray::OffscreenView> ViewportPanel::view(const SceneRenderer::Picture& picture) const {
    if (!shown_) {
        return std::nullopt;
    }
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    ray::OffscreenView view{
        texture_, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), picture.draws};
    view.lighting = picture.lighting;
    if (show_grid) {
        view.grid_eye = camera_.position();
    }
    return view;
}

} // namespace nf::editor
