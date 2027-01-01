// SPDX-License-Identifier: Apache-2.0
//
// The parts of the viewport for modeling: keys, mouse, buttons and what is drawn on the shape.
#include "nexforge/core/log.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace nf::editor {
namespace {

using Element = MeshEditor::Element;
using MeshTool = MeshEditor::Tool;
using Action = MeshEditor::Action;

constexpr ImU32 selected_colour = IM_COL32(255, 150, 40, 255);

bool pressed(ImGuiKey key) { return ImGui::IsKeyPressed(key, false); }

} // namespace

void ViewportPanel::toggle_modeling(Document& document) {
    if (modeling()) {
        mesh_editor_.leave(document);
    } else {
        if (const auto id = document.selection();
            id.valid() && document.scene().components(document.scene().find(id)).bone) {
            document.select(rig_.object()); // With a bone, its object is meant.
        }
        tell(mesh_editor_.enter(document, document.selection()));
    }
}

void ViewportPanel::tell(const Status& status) {
    if (status) {
        return;
    }
    message_ = status.error().message;
    message_until_ = ImGui::GetTime() + 4.0;
    log::info("studio", "{}", message_);
}

void ViewportPanel::draw_message() const {
    if (message_.empty() || ImGui::GetTime() > message_until_) {
        return;
    }
    const ImVec2 text = ImGui::CalcTextSize(message_.c_str());
    const ImVec2 at{corner_.x + (static_cast<float>(extent_.width) - text.x) * 0.5F,
                    corner_.y + static_cast<float>(extent_.height) - text.y - ui::px(64.0F)};
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled({at.x - ui::px(14.0F), at.y - ui::px(8.0F)},
                       {at.x + text.x + ui::px(14.0F), at.y + text.y + ui::px(8.0F)},
                       ui::packed(ui::faded(ui::colour::bar, 0.95F)), ui::px(8.0F));
    list.AddText(at, ui::packed(ui::colour::warning), message_.c_str());
}

void ViewportPanel::begin_tool(Document& document, MeshTool tool) {
    tell(mesh_editor_.begin(document, tool, mapping(), pointer()));
}

void ViewportPanel::act(Document& document, Action action) {
    tell(mesh_editor_.apply(document, action));
}

void ViewportPanel::modeling_keys(Document& document) {
    ImGuiIO& io = ImGui::GetIO();
    if (box_from_) {
        return;
    }
    if (mesh_editor_.running() != MeshTool::None) {
        // Letters choose an axis, and numbers give an exact amount.
        for (const ImWchar character : io.InputQueueCharacters) {
            if (character < 128) {
                mesh_editor_.type(static_cast<char>(character));
            }
        }
        for (const auto& [key, axis] :
             {std::pair{ImGuiKey_X, 0}, std::pair{ImGuiKey_Y, 1}, std::pair{ImGuiKey_Z, 2}}) {
            if (pressed(key)) {
                mesh_editor_.lock_axis(axis);
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
            mesh_editor_.erase_typed();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) {
            mesh_editor_.change_cuts(1);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) {
            mesh_editor_.change_cuts(-1);
        }
        if (pressed(ImGuiKey_Escape)) {
            gizmo_.end();
            mesh_editor_.cancel(document);
        } else if (mesh_editor_.running() != MeshTool::Handles &&
                   (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter))) {
            // What was typed in this very frame counts too.
            mesh_editor_.update(document, mapping(), pointer(), io.KeyCtrl != snap);
            mesh_editor_.confirm(document);
        }
        return;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsAnyItemActive()) {
        return; // Then letters move the camera.
    }
    if (io.KeyCtrl) {
        if (pressed(ImGuiKey_B)) {
            begin_tool(document, MeshTool::Bevel);
        } else if (pressed(ImGuiKey_R)) {
            begin_tool(document, MeshTool::LoopCut);
        } else if (pressed(ImGuiKey_X)) {
            act(document, Action::Dissolve);
        } else if (pressed(ImGuiKey_I)) {
            mesh_editor_.invert_selection();
        }
        return;
    }
    if (io.KeyAlt) {
        if (pressed(ImGuiKey_A)) {
            mesh_editor_.select_nothing();
        } else if (pressed(ImGuiKey_Z)) {
            mesh_editor_.see_through = !mesh_editor_.see_through;
        }
        return;
    }
    for (const auto& [key, element] :
         {std::pair{ImGuiKey_1, Element::Point}, std::pair{ImGuiKey_2, Element::Edge},
          std::pair{ImGuiKey_3, Element::Face}}) {
        if (pressed(key)) {
            mesh_editor_.set_element(element);
        }
    }
    for (const auto& [key, tool] :
         {std::pair{ImGuiKey_G, MeshTool::Move}, std::pair{ImGuiKey_R, MeshTool::Turn},
          std::pair{ImGuiKey_S, MeshTool::Resize}, std::pair{ImGuiKey_E, MeshTool::Extrude},
          std::pair{ImGuiKey_I, MeshTool::Inset}}) {
        if (pressed(key)) {
            begin_tool(document, tool);
            return;
        }
    }
    for (const auto& [key, action] :
         {std::pair{ImGuiKey_F, Action::Fill}, std::pair{ImGuiKey_M, Action::Merge},
          std::pair{ImGuiKey_X, Action::Delete}, std::pair{ImGuiKey_Delete, Action::Delete}}) {
        if (pressed(key)) {
            act(document, action);
        }
    }
    if (pressed(ImGuiKey_A)) {
        mesh_editor_.select_all();
    }
    if (pressed(ImGuiKey_L)) {
        mesh_editor_.select_connected();
    }
}

void ViewportPanel::model_with_mouse(Document& document) {
    const ImGuiIO& io = ImGui::GetIO();
    const ViewportMapping map = mapping();
    const Vec2 mouse{io.MousePos.x, io.MousePos.y};
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    // Tools that follow the mouse until a click.
    if (mesh_editor_.running() != MeshTool::None && mesh_editor_.running() != MeshTool::Handles) {
        if (mesh_editor_.running() == MeshTool::LoopCut && io.MouseWheel != 0.0F) {
            mesh_editor_.change_cuts(io.MouseWheel > 0.0F ? 1 : -1);
        }
        mesh_editor_.update(document, map, pointer(), io.KeyCtrl != snap);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            mesh_editor_.cancel(document);
        } else if (clicked) {
            mesh_editor_.confirm(document);
        }
        gizmo_.end();
        right_from_.reset();
        return;
    }

    // The coloured handles.
    const auto place_handles = [&] {
        if (mesh_editor_.any_selected()) {
            gizmo_.update(mesh_editor_.world(), mesh_editor_.centre(), map);
        }
    };
    place_handles();
    const bool handles = mesh_editor_.any_selected() && gizmo_.visible();
    if (clicked) {
        const Gizmo::Handle handle = handles ? gizmo_.handle_at(mouse) : Gizmo::Handle::None;
        if (handle != Gizmo::Handle::None && gizmo_.begin(handle, pointer())) {
            begin_tool(document, MeshTool::Handles);
        } else {
            box_from_ = mouse;
        }
    }
    if (gizmo_.dragging()) {
        if (mesh_editor_.running() != MeshTool::Handles) {
            gizmo_.end(); // Cancelled with a key.
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            gizmo_.end();
            mesh_editor_.confirm(document);
        } else if (const auto change = gizmo_.drag_matrix(pointer(), io.KeyCtrl != snap)) {
            mesh_editor_.transform(document, *change);
        }
        place_handles();
    }

    // Clicking selects, and drawing a box selects what is in it.
    if (box_from_) {
        const bool is_box = std::hypot(mouse.x - box_from_->x, mouse.y - box_from_->y) > 5.0F;
        const bool add = io.KeyShift || io.KeyCtrl;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            box_from_.reset();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (is_box) {
                mesh_editor_.select_box(map, *box_from_, mouse, add);
            } else {
                mesh_editor_.click(map, pointer(), add, io.KeyAlt);
            }
            box_from_.reset();
            place_handles();
        } else if (is_box) {
            ImDrawList& list = *ImGui::GetWindowDrawList();
            const ImVec2 from{box_from_->x, box_from_->y};
            list.AddRectFilled(from, io.MousePos, IM_COL32(255, 150, 40, 30));
            list.AddRect(from, io.MousePos, IM_COL32(255, 150, 40, 200));
        }
    }

    // A right click without dragging opens the menu.
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        right_from_ = mouse;
    }
    if (right_from_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        if (std::hypot(mouse.x - right_from_->x, mouse.y - right_from_->y) < 5.0F) {
            ImGui::OpenPopup("modeling menu");
        }
        right_from_.reset();
    }
    draw_modeling_menu(document);
}

void ViewportPanel::draw_modeling_menu(Document& document) {
    if (!ImGui::BeginPopup("modeling menu")) {
        return;
    }
    const auto item = [](const char* symbol, const char* name, const char* key) {
        return ImGui::MenuItem((std::string(symbol) + "   " + name).c_str(), key);
    };
    for (const auto& [symbol, name, key, tool] :
         {std::tuple{icon::extrude, "Extrude", "E", MeshTool::Extrude},
          std::tuple{icon::inset, "Inset faces", "I", MeshTool::Inset},
          std::tuple{icon::bevel, "Bevel edges", "Ctrl+B", MeshTool::Bevel},
          std::tuple{icon::loop_cut, "Loop cut", "Ctrl+R", MeshTool::LoopCut},
          std::tuple{icon::move, "Move", "G", MeshTool::Move},
          std::tuple{icon::rotate, "Rotate", "R", MeshTool::Turn},
          std::tuple{icon::scale, "Scale", "S", MeshTool::Resize}}) {
        if (item(symbol, name, key)) {
            begin_tool(document, tool);
        }
    }
    ImGui::Separator();
    for (const auto& [symbol, name, key, action] :
         {std::tuple{icon::subdivide, "Subdivide faces", "", Action::Subdivide},
          std::tuple{icon::fill, "Fill hole or points", "F", Action::Fill},
          std::tuple{icon::merge, "Merge points", "M", Action::Merge},
          std::tuple{icon::merge, "Merge close points", "", Action::MergeClose},
          std::tuple{icon::face, "Dissolve edges", "Ctrl+X", Action::Dissolve},
          std::tuple{icon::rotate, "Flip faces", "", Action::Flip},
          std::tuple{icon::remove, "Delete", "X", Action::Delete}}) {
        if (item(symbol, name, key)) {
            act(document, action);
        }
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Select all", "A")) {
        mesh_editor_.select_all();
    }
    if (ImGui::MenuItem("Select nothing", "Alt+A")) {
        mesh_editor_.select_nothing();
    }
    if (ImGui::MenuItem("Invert selection", "Ctrl+I")) {
        mesh_editor_.invert_selection();
    }
    if (ImGui::MenuItem("Select connected", "L")) {
        mesh_editor_.select_connected();
    }
    ImGui::EndPopup();
}

void ViewportPanel::draw_modeling_tools(Document& document) {
    const float size = ui::px(28.0F);
    const float gap = ui::px(2.0F);
    const float margin = ui::px(12.0F);
    // Behind the other buttons, at the right.
    const float wide = modeling() ? ui::group_width(5) : ui::group_width(1);
    const float right =
        corner_.x + static_cast<float>(extent_.width) - margin - wide - statistics_width_;
    ImGui::SetCursorScreenPos({right, corner_.y + margin});
    ui::begin_group({wide, size});
    if (modeling()) {
        for (const auto& [symbol, name, key, help, element] :
             {std::tuple{icon::point, "points", "1", "Select points. Key: 1", Element::Point},
              std::tuple{icon::edge, "edges", "2", "Select edges. Key: 2", Element::Edge},
              std::tuple{icon::face, "faces", "3", "Select faces. Key: 3", Element::Face}}) {
            if (ui::icon_button({.icon = symbol,
                                 .id = name,
                                 .help = help,
                                 .active = mesh_editor_.element() == element,
                                 .key = key}) &&
                !tool_running()) {
                mesh_editor_.set_element(element);
            }
            ImGui::SameLine(0.0F, gap);
        }
        if (ui::icon_button({.icon = icon::see_through,
                             .id = "see through",
                             .help = "Also show and select what is behind. Key: Alt+Z",
                             .active = mesh_editor_.see_through})) {
            mesh_editor_.see_through = !mesh_editor_.see_through;
        }
        ImGui::SameLine(0.0F, gap);
        if (ui::icon_button({.icon = icon::check,
                             .id = "done",
                             .help = "Done with modeling. Key: Tab",
                             .active = true,
                             .active_colour = ui::colour::play})) {
            mesh_editor_.leave(document);
            return;
        }
    } else {
        if (ui::icon_button({.icon = icon::modeling,
                             .id = "model",
                             .help = "Model the selected shape: change its points, edges and "
                                     "faces. Key: Tab",
                             .enabled = document.selection().valid()})) {
            toggle_modeling(document);
        }
        return;
    }

    // The tools, one below the other.
    const float x = corner_.x + margin;
    float y = corner_.y + margin + size + ui::px(20.0F);
    constexpr int count = 9;
    const float tall = size * count + gap * (count - 1);
    if (y + tall + ui::px(50.0F) > corner_.y + static_cast<float>(extent_.height)) {
        return; // They are in the menu of the right mouse button too.
    }
    ImGui::SetCursorScreenPos({x, y});
    ui::begin_group({size, tall});
    const auto button = [&](const char* symbol, const char* name, const char* help, bool active) {
        ImGui::SetCursorScreenPos({x, y});
        y += size + gap;
        return ui::icon_button({.icon = symbol, .id = name, .help = help, .active = active}) &&
               !tool_running();
    };
    for (const auto& [symbol, name, help, tool] :
         {std::tuple{icon::extrude, "extrude", "Extrude: pull faces out. Key: E",
                     MeshTool::Extrude},
          std::tuple{icon::inset, "inset", "Inset: a border inside faces. Key: I", MeshTool::Inset},
          std::tuple{icon::bevel, "bevel", "Bevel: cut edges off. Key: Ctrl+B", MeshTool::Bevel},
          std::tuple{icon::loop_cut, "loop cut",
                     "Loop cut: a new line of edges all around. Key: Ctrl+R", MeshTool::LoopCut}}) {
        if (button(symbol, name, help, mesh_editor_.running() == tool)) {
            begin_tool(document, tool);
        }
    }
    for (const auto& [symbol, name, help, action] :
         {std::tuple{icon::subdivide, "subdivide", "Subdivide: cut faces into smaller ones",
                     Action::Subdivide},
          std::tuple{icon::fill, "fill", "Fill: close a hole, or connect points. Key: F",
                     Action::Fill},
          std::tuple{icon::merge, "merge", "Merge: make one point of several. Key: M",
                     Action::Merge},
          std::tuple{icon::face, "dissolve",
                     "Dissolve: remove edges, but keep the surface. Key: Ctrl+X", Action::Dissolve},
          std::tuple{icon::remove, "delete part", "Delete the selected part. Key: X",
                     Action::Delete}}) {
        if (button(symbol, name, help, false)) {
            act(document, action);
        }
    }
}

void ViewportPanel::draw_mesh() {
    const ViewportMapping map = mapping();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float unit = ImGui::GetFontSize() / 16.0F;
    const geometry::PolyMesh& mesh = mesh_editor_.mesh();
    const MeshEditor::Visible& seen = mesh_editor_.visible(map);
    const Mat4& world = mesh_editor_.world();

    std::vector<std::optional<Vec2>> places;
    places.reserve(mesh.points.size());
    for (const Vec3 p : mesh.points) {
        places.push_back(map.to_screen(transform_point(world, p)));
    }
    const auto screen = [&](std::uint32_t p) { return ImVec2{places[p]->x, places[p]->y}; };

    for (const std::uint32_t f : mesh_editor_.faces()) {
        if (!seen.faces[f]) {
            continue;
        }
        const auto cut = geometry::triangulate(mesh, f);
        for (std::size_t i = 0; i < cut.size(); i += 3) {
            if (places[cut[i]] && places[cut[i + 1]] && places[cut[i + 2]]) {
                list.AddTriangleFilled(screen(cut[i]), screen(cut[i + 1]), screen(cut[i + 2]),
                                       IM_COL32(255, 150, 40, 70));
            }
        }
    }
    // Selected edges last, so that they are on top.
    const auto edges = mesh_editor_.edges().all();
    for (const bool chosen : {false, true}) {
        for (std::size_t e = 0; e < edges.size(); ++e) {
            const auto [a, b] = edges[e].edge;
            if (!seen.edges[e] || !places[a] || !places[b] ||
                mesh_editor_.selected_edges().contains(edges[e].edge) != chosen) {
                continue;
            }
            list.AddLine(screen(a), screen(b), chosen ? selected_colour : IM_COL32(20, 22, 26, 210),
                         (chosen ? 2.6F : 1.3F) * unit);
        }
    }
    if (mesh_editor_.element() == Element::Point) {
        for (std::uint32_t p = 0; p < mesh.points.size(); ++p) {
            if (!seen.points[p] || !places[p]) {
                continue;
            }
            const bool chosen = mesh_editor_.points().contains(p);
            const float half = (chosen ? 4.0F : 3.0F) * unit;
            const ImVec2 at = screen(p);
            list.AddRectFilled({at.x - half, at.y - half}, {at.x + half, at.y + half},
                               chosen ? selected_colour : IM_COL32(20, 22, 26, 255));
        }
    } else if (mesh_editor_.element() == Element::Face) {
        for (std::uint32_t f = 0; f < mesh.faces.size(); ++f) {
            const auto at =
                seen.faces[f]
                    ? map.to_screen(transform_point(world, geometry::face_centre(mesh, f)))
                    : std::nullopt;
            if (at) {
                list.AddCircleFilled({at->x, at->y}, 2.4F * unit,
                                     mesh_editor_.faces().contains(f) ? selected_colour
                                                                      : IM_COL32(20, 22, 26, 220));
            }
        }
    }
    for (const auto& [from, to] : mesh_editor_.preview()) {
        const auto a = map.to_screen(from);
        const auto b = map.to_screen(to);
        if (a && b) {
            list.AddLine({a->x, a->y}, {b->x, b->y}, IM_COL32(255, 225, 90, 255), 2.4F * unit);
        }
    }
    // Shows along which line a tool is held.
    if (const auto axis = mesh_editor_.locked_axis()) {
        const Vec3 centre = mesh_editor_.centre();
        const Vec3 way{*axis == 0 ? 1.0F : 0.0F, *axis == 1 ? 1.0F : 0.0F,
                       *axis == 2 ? 1.0F : 0.0F};
        const float reach = map.metres_per_pixel(centre) * 900.0F;
        const auto a = map.to_screen(centre - way * reach);
        const auto b = map.to_screen(centre + way * reach);
        constexpr std::array colours{IM_COL32(235, 75, 75, 170), IM_COL32(110, 205, 75, 170),
                                     IM_COL32(80, 140, 255, 170)};
        if (a && b) {
            list.AddLine({a->x, a->y}, {b->x, b->y}, colours.at(static_cast<std::size_t>(*axis)),
                         1.5F * unit);
        }
    }

    const bool running = mesh_editor_.running() != MeshTool::None;
    if (mesh_editor_.any_selected() && (!running || mesh_editor_.running() == MeshTool::Handles)) {
        draw_gizmo();
    }
    std::string hint = mesh_editor_.describe();
    if (mesh_editor_.running() == MeshTool::LoopCut) {
        hint += "    Wheel: more cuts    Click: cut    Esc: cancel";
    } else if (mesh_editor_.running() == MeshTool::Inset ||
               mesh_editor_.running() == MeshTool::Bevel) {
        hint += "    Type a number    Ctrl: even steps    Click: done    Esc: cancel";
    } else if (mesh_editor_.running() == MeshTool::Handles) {
        hint = "Ctrl: even steps    Esc: cancel";
    } else if (running) {
        hint += "    X, Y, Z: one axis    Type a number    Ctrl: even steps    Click: done    "
                "Esc: cancel";
    } else {
        hint = "Click or draw a box: select (Shift: more, Alt: whole line)    G R S: move, "
               "rotate, scale    E: extrude    Right click: menu    Tab: done";
    }
    draw_hint(hint.c_str());
}

} // namespace nf::editor
