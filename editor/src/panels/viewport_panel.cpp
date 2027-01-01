// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "panels/effects_panel.hpp"
#include "panels/materials_panel.hpp"
#include "panels/panels.hpp"

#include "ui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

namespace nf::editor {

ViewportPanel::~ViewportPanel() {
    if (texture_ != ray::TextureHandle{}) {
        (void)renderer_.destroy_texture(texture_);
    }
}

Status ViewportPanel::make_texture(ray::Extent wanted) {
    if (texture_ != ray::TextureHandle{}) {
        // First, since two large ones may not fit into memory.
        NF_RETURN_IF_ERROR(renderer_.destroy_texture(std::exchange(texture_, {})));
    }
    made_.reset();
    extent_ = wanted;
    // On a screen that is this large already, twice the size would be too much.
    constexpr std::uint32_t largest = 3840;
    const bool doubled =
        quality == PictureQuality::Best && std::max(wanted.width, wanted.height) <= largest;
    const std::uint32_t factor = doubled ? 2 : 1;
    const ray::Extent size{wanted.width * factor, wanted.height * factor};
    auto created = renderer_.create_render_texture(size, quality != PictureQuality::Fast);
    if (!created && quality != PictureQuality::Fast) {
        log::warning("studio", "There is not enough memory for this quality, so it is lower: {}",
                     created.error().message);
        quality = PictureQuality::Fast;
        created = renderer_.create_render_texture(wanted);
    }
    if (!created) {
        return created.error();
    }
    texture_ = created.value();
    drawn_ = quality == PictureQuality::Fast ? wanted : size;
    made_ = quality;
    return {};
}

void ViewportPanel::draw_quality_items() {
    struct Choice {
        const char* name;
        const char* help;
        PictureQuality quality;
    };
    for (const Choice& choice :
         {Choice{"Fast", "For slow computers", PictureQuality::Fast},
          Choice{"Smooth", "Smooth edges and finer clouds", PictureQuality::Smooth},
          Choice{"Best (4K)",
                 "Draws at twice the width and height, and makes that smaller. A view of "
                 "1920 x 1080 is drawn in 4K. Needs a good graphics card",
                 PictureQuality::Best}}) {
        if (ImGui::MenuItem(choice.name, nullptr, quality == choice.quality)) {
            quality = choice.quality;
        }
        ImGui::SetItemTooltip("%s", choice.help);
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
        if (wanted != extent_ || made_ != quality) {
            status = make_texture(wanted);
            shown_ = made_.has_value();
        }
    }
    statistics_width_ = 0.0F;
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
        draw_statistics();
        if (playing) {
            // Nobody should wonder later why changes are gone.
            const char* note = "Playing. Changes are not possible now.";
            const ImVec2 text = ImGui::CalcTextSize(note);
            const ImVec2 at{corner.x + (size.x - text.x) * 0.5F, corner.y + ui::px(14.0F)};
            ImGui::GetWindowDrawList()->AddRectFilled(
                {at.x - ui::px(12.0F), at.y - ui::px(6.0F)},
                {at.x + text.x + ui::px(12.0F), at.y + text.y + ui::px(6.0F)},
                ui::packed(ui::faded(ui::colour::bar, 0.9F)), ui::px(14.0F));
            ImGui::GetWindowDrawList()->AddText(at, ui::packed(ui::colour::play), note);
            ImGui::GetWindowDrawList()->AddRect(corner, {corner.x + size.x, corner.y + size.y},
                                                ui::packed(ui::colour::play), 0.0F,
                                                ImGui::GetFontSize() / 5.0F);
        } else if (clean) {
            draw_hint("F5: play    WASD, Q, E: move    Right drag: look around");
        } else {
            mesh_editor_.sync(document);
            sync_rig(document);
            if (modeling() && document.selection() != mesh_editor_.entity()) {
                mesh_editor_.leave(document); // Something else was selected or created.
            }
            if (modeling()) {
                model_with_mouse(document);
                draw_mesh();
            } else {
                accept_drop(document.scene());
                if (rigging && rig_.mode() == RigEditor::Mode::Paint && rig_.object().valid()) {
                    draw_bones(document);
                    paint_with_mouse(document);
                    draw_hint(rig_hint());
                } else {
                    const bool joints =
                        rigging && rig_.object().valid() && rig_.mode() == RigEditor::Mode::Build;
                    // The handles of the whole object would be in the way of its joints.
                    hide_gizmo_ = rigging && !rig_.bones().empty() && !rig_.bone().valid();
                    if (!joints || !place_joints(document)) {
                        use_mouse(document);
                    } else {
                        gizmo_.update(document, mapping());
                    }
                    draw_overlay(document);
                }
            }
            draw_toolbar(document);
            draw_message();
        }
    }
    ImGui::End();
    return status;
}

void ViewportPanel::move_camera(float height) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool cutting = mesh_editor_.running() == MeshEditor::Tool::LoopCut;
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0F && !cutting) {
        camera_.zoom(io.MouseWheel);
    }
    if (!ImGui::IsItemActive()) {
        return;
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
        ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        return; // In a slow frame, the mouse may have come a long way before the click.
    }
    const float right = io.MouseDelta.x / height;
    const float down = io.MouseDelta.y / height;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
        (ImGui::IsMouseDown(ImGuiMouseButton_Right) && io.KeyShift && !flying_)) {
        camera_.pan(right, down);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right) && !tool_running()) {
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
    // While modeling, these keys are tools, except while looking around.
    if (modeling() || (rigging && rig_.mode() == RigEditor::Mode::Build && !rig_.bones().empty())) {
        allowed = allowed && !tool_running() && ImGui::IsMouseDown(ImGuiMouseButton_Right);
    }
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
    // Before the mouse was ever in the window, it has no place. The middle is as good as any.
    const ImVec2 mouse = ImGui::IsMousePosValid()
                             ? ImGui::GetIO().MousePos
                             : ImVec2{corner_.x + static_cast<float>(extent_.width) * 0.5F,
                                      corner_.y + static_cast<float>(extent_.height) * 0.5F};
    const float x = (mouse.x - map.corner.x) / map.size.x * 2.0F - 1.0F;
    const float y = (mouse.y - map.corner.y) / map.size.y * 2.0F - 1.0F;
    return {{mouse.x, mouse.y}, {map.eye, camera_.ray_direction(x, y, map.size.x / map.size.y)}};
}

void ViewportPanel::use_mouse(Document& document) {
    const ImGuiIO& io = ImGui::GetIO();
    gizmo_.update(document, mapping());

    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Gizmo::Handle handle =
            hide_gizmo_ ? Gizmo::Handle::None : gizmo_.handle_at({io.MousePos.x, io.MousePos.y});
        if (handle != Gizmo::Handle::None) {
            (void)gizmo_.begin(document, handle, pointer());
        } else {
            // The symbols of lights are in front of everything.
            scene::EntityId id = light_at(document.scene(), {io.MousePos.x, io.MousePos.y});
            if (!id.valid() && (show_bones || rig_.bone().valid())) {
                id = bone_at(document.scene(), {io.MousePos.x, io.MousePos.y});
            }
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
        } else if (const auto changes = gizmo_.drag(pointer(), io.KeyCtrl != snap);
                   !changes.empty()) {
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
        drop_ = Drop{path_from_utf8(file), {}, place_at(scene, pointer().ray)};
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(effect_payload)) {
        drop_ = Drop{{},
                     std::string(static_cast<const char*>(payload->Data),
                                 static_cast<std::size_t>(payload->DataSize)),
                     place_at(scene, pointer().ray)};
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(material_payload)) {
        drop_ = Drop{};
        drop_->material = path_from_utf8(
            {static_cast<const char*>(payload->Data), static_cast<std::size_t>(payload->DataSize)});
        if (const auto hit = picker_.pick(scene, pointer().ray)) {
            drop_->on = scene.id(hit->entity);
        }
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
        const auto& components = scene.components(entity);
        const auto place = components.light || components.particles || components.effect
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
        const auto& components = document.scene().components(entity);
        const auto& light = components.light;
        const Vec3 position = transform_point(world, {});
        const auto place = light || components.particles || components.effect
                               ? map.to_screen(position)
                               : std::nullopt;
        if (!place) {
            return;
        }
        const bool selected = document.is_selected(document.scene().id(entity));
        const ImU32 colour = selected ? IM_COL32(255, 150, 40, 255) : IM_COL32(255, 235, 160, 230);
        const ImVec2 centre{place->x, place->y};
        if (!light) { // Particles, which may not be there right now.
            const float size = ImGui::GetFontSize() * 1.1F;
            const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0F, icon::fire);
            list.AddCircleFilled(centre, 10.0F * unit, IM_COL32(10, 16, 22, 150));
            list.AddText(ImGui::GetFont(), size,
                         {centre.x - text.x * 0.5F, centre.y - text.y * 0.5F}, colour, icon::fire);
            return;
        }
        const bool moon = light->type == scene::LightComponent::Type::Moon;
        if (moon) { // A crescent.
            list.PathArcTo(centre, 8.0F * unit, radians(-60.0F), radians(150.0F));
            list.PathArcTo({centre.x - 3.5F * unit, centre.y - 2.5F * unit}, 7.0F * unit,
                           radians(120.0F), radians(-30.0F));
            list.PathFillConcave(colour);
        } else {
            list.AddCircleFilled(centre, 5.0F * unit, colour);
        }
        for (int ray = 0; ray < 8 && !moon; ++ray) {
            const float angle = static_cast<float>(ray) * radians(45.0F);
            const float x = std::cos(angle) * unit;
            const float y = std::sin(angle) * unit;
            list.AddLine({centre.x + x * 7.5F, centre.y + y * 7.5F},
                         {centre.x + x * 11.0F, centre.y + y * 11.0F}, colour, 2.0F * unit);
        }
        if (selected && light->type != scene::LightComponent::Type::Point) {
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
        if (rigging && id == rig_.object() && !rig_.bones().empty()) {
            continue; // The bones are what matters, and say enough.
        }
        const scene::Entity entity = document.scene().find(id);
        const ImU32 colour =
            id == document.selection() ? IM_COL32(255, 150, 40, 255) : IM_COL32(255, 150, 40, 150);
        for (const auto& [a, b] : picker_.outline(document.scene(), entity, map.eye)) {
            const auto from = map.to_screen(a);
            const auto to = map.to_screen(b);
            if (from && to) {
                list.AddLine(to_imgui(*from), to_imgui(*to), colour, 2.0F * unit);
            }
        }
    }

    draw_lights(document);
    draw_bones(document);

    if (!hide_gizmo_) {
        draw_gizmo();
    }
    draw_hint(gizmo_.dragging() ? "Ctrl: even steps    Esc: cancel"
              : rigging         ? rig_hint()
                                : "WASD, Q, E: move (Shift: faster)    Right drag: look around    "
                                  "Wheel: zoom    F: focus    Click: select    Tab: model");
}

void ViewportPanel::draw_gizmo() const {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const auto to_imgui = [](Vec2 v) { return ImVec2{v.x, v.y}; };
    const float unit = ImGui::GetFontSize() / 16.0F; // Follows the interface scale.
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
}

void ViewportPanel::draw_statistics() {
    if (statistics.empty()) {
        return;
    }
    const auto size_of = [](std::size_t line) {
        return ImGui::GetFontSize() * (line == 0 ? 1.25F : 0.88F);
    };
    ImVec2 box{0.0F, 0.0F};
    for (std::size_t i = 0; i < statistics.size(); ++i) {
        const ImVec2 text =
            ImGui::GetFont()->CalcTextSizeA(size_of(i), FLT_MAX, 0.0F, statistics[i].c_str());
        box = {std::max(box.x, text.x), box.y + size_of(i) * 1.25F};
    }
    // Does not get narrower all the time with the numbers.
    const float width = std::max(box.x + ui::px(20.0F), ui::px(150.0F));
    const float margin = ui::px(12.0F);
    const ImVec2 low{corner_.x + static_cast<float>(extent_.width) - margin - width,
                     corner_.y + margin};
    if (low.x < corner_.x + ui::px(420.0F)) {
        return; // The tools need the space.
    }
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(low, {low.x + width, low.y + box.y + ui::px(12.0F)},
                       ui::packed(ui::faded(ui::colour::bar, 0.80F)), ui::px(8.0F));
    float y = low.y + ui::px(6.0F);
    for (std::size_t i = 0; i < statistics.size(); ++i) {
        list.AddText(i == 0 ? ui::bold() : ImGui::GetFont(), size_of(i), {low.x + ui::px(10.0F), y},
                     ui::packed(ui::colour::text), statistics[i].c_str());
        y += size_of(i) * 1.25F;
    }
    statistics_width_ = width + ui::px(8.0F);
}

void ViewportPanel::draw_hint(const char* hint) const {
    const ViewportMapping map = mapping();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float margin = ImGui::GetStyle().WindowPadding.x;
    const ImVec2 text = ImGui::CalcTextSize(hint);
    const ImVec2 at{map.corner.x + margin + ui::px(8.0F),
                    map.corner.y + map.size.y - text.y - margin - ui::px(4.0F)};
    if (text.x + margin * 4.0F < map.size.x) {
        list.AddRectFilled({at.x - ui::px(10.0F), at.y - ui::px(5.0F)},
                           {at.x + text.x + ui::px(10.0F), at.y + text.y + ui::px(5.0F)},
                           ui::packed(ui::faded(ui::colour::bar, 0.72F)), ui::px(8.0F));
        list.AddText(at, ui::packed(ui::faded(ui::colour::text, 0.72F)), hint);
    }
}

void ViewportPanel::draw_toolbar(Document& document) {
    const float margin = ui::px(12.0F);
    const float size = ui::px(28.0F);
    const float gap = ui::px(2.0F);
    float x = corner_.x + margin;
    const float y = corner_.y + margin;
    const auto group = [&](int buttons) {
        ImGui::SetCursorScreenPos({x, y});
        const float width = ui::group_width(buttons);
        ui::begin_group({width, size});
        x += width + ui::px(16.0F);
    };

    group(4);
    struct ToolButton {
        Tool tool;
        ui::IconButton look;
    };
    const std::array tools{
        ToolButton{Tool::Select,
                   {.icon = icon::cursor, .id = "Select", .help = "Select. Key: 1", .key = "1"}},
        ToolButton{Tool::Move,
                   {.icon = icon::move, .id = "Move", .help = "Move. Key: 2", .key = "2"}},
        ToolButton{Tool::Rotate,
                   {.icon = icon::rotate, .id = "Rotate", .help = "Rotate. Key: 3", .key = "3"}},
        ToolButton{Tool::Scale,
                   {.icon = icon::scale,
                    .id = "Scale",
                    .help = "Scale, always along the object's own axes. Key: 4",
                    .key = "4"}}};
    for (ToolButton button : tools) {
        button.look.active = gizmo_.tool == button.tool;
        if (modeling()) {
            button.look.key = nullptr; // There, the numbers are for points, edges and faces.
            button.look.help = button.look.id;
        }
        if (ui::icon_button(button.look)) {
            set_tool(button.tool);
        }
        ImGui::SameLine(0.0F, gap);
    }

    group(6);
    const bool local = gizmo_.axes == Axes::Local;
    if (ui::icon_button({.icon = local ? icon::local : icon::world,
                         .id = "axes",
                         .help = local ? "The handles follow the object. Click for the world"
                                       : "The handles follow the world. Click for the object"})) {
        gizmo_.axes = local ? Axes::World : Axes::Local;
    }
    ImGui::SameLine(0.0F, gap);
    if (ui::icon_button({.icon = icon::snap,
                         .id = "snap",
                         .help = "Move, rotate and scale in even steps. Ctrl does the opposite",
                         .active = snap})) {
        snap = !snap;
    }
    ImGui::SameLine(0.0F, gap);
    if (ui::icon_button({.icon = icon::grid,
                         .id = "grid",
                         .help = "Show the ground grid",
                         .active = show_grid})) {
        show_grid = !show_grid;
    }
    ImGui::SameLine(0.0F, gap);
    if (ui::icon_button({.icon = icon::sky,
                         .id = "sky",
                         .help = "Show sky, clouds and fog here. Hiding them makes slow "
                                 "computers faster, and changes nothing in the scene",
                         .active = show_sky})) {
        show_sky = !show_sky;
    }
    ImGui::SameLine(0.0F, gap);
    if (ui::icon_button({.icon = icon::fire,
                         .id = "effects",
                         .help = "Let fire, smoke and other effects run here all the time. "
                                 "Without it, they show the time of the timeline",
                         .active = live_effects})) {
        live_effects = !live_effects;
    }
    ImGui::SameLine(0.0F, gap);
    if (ui::icon_button({.icon = icon::quality,
                         .id = "quality",
                         .help = "Quality of the picture: fast, smooth, or best in 4K"})) {
        ImGui::OpenPopup("quality menu");
    }
    if (ImGui::BeginPopup("quality menu")) {
        draw_quality_items();
        ImGui::EndPopup();
    }
    draw_modeling_tools(document);
}

void ViewportPanel::focus_on(const Document& document, scene::EntityId id) {
    const scene::Entity entity = document.scene().find(id);
    if (entity != scene::Entity{}) {
        camera_.set_target(picker_.centre(document.scene(), entity));
    }
}

std::optional<ray::OffscreenView> ViewportPanel::view(const SceneRenderer::Picture& picture) {
    if (!shown_) {
        return std::nullopt;
    }
    const float aspect = static_cast<float>(extent_.width) / static_cast<float>(extent_.height);
    ray::OffscreenView view{
        texture_, {0.045F, 0.055F, 0.075F, 1.0F}, camera_.view_projection(aspect), picture.draws};
    view.lighting = picture.lighting;
    view.particles = picture.particles;
    view.waters = picture.waters;
    view.time = picture.time;
    if (view.lighting && !show_sky) {
        view.lighting->sky.reset();
        view.lighting->fog.reset();
    }
    if (view.lighting && view.lighting->sky && view.lighting->sky->clouds) {
        // Clouds are the most expensive part. While something moves nobody looks at details,
        // so the fine ones come as soon as everything rests.
        const ray::Clouds& clouds = *view.lighting->sky->clouds;
        const bool moves = view.view_projection != last_camera_ || clouds.drift != last_drift_;
        last_camera_ = view.view_projection;
        last_drift_ = clouds.drift;
        const float pixels = static_cast<float>(drawn_.width) * static_cast<float>(drawn_.height);
        const float most =
            quality == PictureQuality::Best     ? (moves ? 960.0F * 540.0F : 1920.0F * 1080.0F)
            : quality == PictureQuality::Smooth ? (moves ? 640.0F * 360.0F : 1280.0F * 720.0F)
                                                : 640.0F * 360.0F;
        const float finest = quality == PictureQuality::Smooth ? 1.0F : 0.5F;
        view.lighting->sky->clouds->detail = std::min(finest, std::sqrt(most / pixels));
    }
    if (show_grid && !clean) {
        view.grid_eye = camera_.position();
        // Seen on the screen, the lines are as wide as with every other quality.
        view.grid_line_width = static_cast<float>(drawn_.width) / static_cast<float>(extent_.width);
    }
    return view;
}

} // namespace nf::editor
