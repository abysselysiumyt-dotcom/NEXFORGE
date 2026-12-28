// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;

constexpr const char* payload_type = "NEXFORGE_ENTITY";
/// Deeper levels are not shown, because each one takes up stack space.
constexpr int max_depth = 200;

/// A place beside what is there, so that a new object does not appear inside another one.
scene::Transform free_place(const scene::Scene& scene,
                            const std::optional<scene::ShapeComponent>& shape) {
    const bool flat = !shape || shape->shape == scene::Shape::Plane;
    scene::Transform place;
    place.position.y = flat ? 0.0F : 0.5F; // Standing on the ground.
    const auto taken = [&] {
        return std::ranges::any_of(scene.children({}), [&](Entity entity) {
            const auto& other = scene.shape(entity);
            const Vec3 offset = scene.local(entity).position - place.position;
            return other && other->shape != scene::Shape::Plane && std::abs(offset.x) < 1.2F &&
                   std::abs(offset.y) < 1.2F && std::abs(offset.z) < 1.2F;
        });
    };
    while (!flat && taken() && place.position.x < 1000.0F) {
        place.position.x += 1.5F;
    }
    return place;
}

} // namespace

void report(const Status& status) {
    if (!status) {
        log::error("studio", status.error());
    }
}

void draw_create_menu(Document& document, EntityId parent) {
    const auto item = [&](const char* label, std::optional<scene::ShapeComponent> shape) {
        if (ImGui::MenuItem(label)) {
            if (const auto created = document.create(
                    label, shape, parent,
                    parent.valid() ? scene::Transform{} : free_place(document.scene(), shape));
                !created) {
                report(created.error());
            }
        }
    };
    constexpr Vec3 grey{0.6F, 0.6F, 0.6F};
    item("Cube", scene::ShapeComponent{scene::Shape::Cube, grey});
    item("Sphere", scene::ShapeComponent{scene::Shape::Sphere, grey});
    item("Plane", scene::ShapeComponent{scene::Shape::Plane, grey});
    item("Empty", std::nullopt);
}

void HierarchyPanel::start_renaming(const Document& document) {
    const Entity entity = document.scene().find(document.selection());
    if (entity != Entity{}) {
        renaming_ = document.selection();
        new_name_ = document.scene().name(entity);
        focus_name_ = true;
    }
}

void HierarchyPanel::draw(Document& document) {
    if (ImGui::Begin("Hierarchy")) {
        if (ImGui::Button("Create")) {
            ImGui::OpenPopup("create");
        }
        if (ImGui::BeginPopup("create")) {
            draw_create_menu(document, {});
            ImGui::EndPopup();
        }
        ImGui::Separator();

        if (ImGui::BeginChild("tree")) {
            for (const Entity entity : document.scene().children({})) {
                draw_entity(document, entity, 0);
            }
            // The empty space below: click to select nothing, drop to move an entity to
            // the top level.
            const ImVec2 rest = ImGui::GetContentRegionAvail();
            ImGui::InvisibleButton(
                "rest", {std::max(rest.x, 1.0F), std::max(rest.y, ImGui::GetFrameHeight())});
            if (ImGui::IsItemClicked()) {
                document.select({});
            }
            accept_drop({});
            if (ImGui::BeginPopupContextItem("rest menu")) {
                draw_create_menu(document, {});
                ImGui::EndPopup();
            }
        }
        ImGui::EndChild();
    }
    focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    ImGui::End();

    last_selection_ = document.selection();
    if (change_) {
        std::exchange(change_, nullptr)(document);
    }
}

void HierarchyPanel::draw_entity(Document& document, Entity entity, int depth) {
    const scene::Scene& scene = document.scene();
    const EntityId id = scene.id(entity);
    const auto children = scene.children(entity);
    ImGui::PushID(static_cast<int>(id.low));
    ImGui::PushID(static_cast<int>(id.high));

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen |
                               ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (document.is_selected(id)) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    // Open the parents of an entity that was just selected somewhere else.
    if (document.selection() != last_selection_ && document.selection().valid() &&
        scene.is_ancestor(entity, scene.find(document.selection()))) {
        ImGui::SetNextItemOpen(true);
    }

    const bool renaming = renaming_ == id;
    const std::string& name = scene.name(entity);
    const char* label = renaming ? "" : name.empty() ? "(no name)" : name.c_str();
    // Not part of the format string, since a name may contain anything.
    const bool open = ImGui::TreeNodeEx("node", flags, "%s", label);
    if (renaming) {
        draw_name_editor(id);
    } else {
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            if (ImGui::GetIO().KeyCtrl) {
                document.toggle_selected(id);
            } else {
                document.select(id);
            }
        }
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload(payload_type, &id, sizeof(id));
            ImGui::TextUnformatted(label);
            ImGui::EndDragDropSource();
        }
        accept_drop(id);
        if (ImGui::BeginPopupContextItem()) {
            if (!document.is_selected(id)) {
                document.select(id);
            }
            if (ImGui::BeginMenu("Create inside")) {
                // Not right away: the tree must not change while it is drawn.
                for (const auto& [text, shape] :
                     {std::pair<const char*, std::optional<scene::Shape>>{"Cube",
                                                                          scene::Shape::Cube},
                      {"Sphere", scene::Shape::Sphere},
                      {"Plane", scene::Shape::Plane},
                      {"Empty", std::nullopt}}) {
                    if (ImGui::MenuItem(text)) {
                        change_ = [parent = id, text, shape](Document& d) {
                            std::optional<scene::ShapeComponent> component;
                            if (shape) {
                                component = scene::ShapeComponent{*shape, {0.6F, 0.6F, 0.6F}};
                            }
                            if (const auto created = d.create(text, component, parent); !created) {
                                report(created.error());
                            }
                        };
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Rename", "F2")) {
                start_renaming(document);
            }
            if (ImGui::MenuItem("Duplicate", "Ctrl+D")) {
                change_ = [](Document& d) { report(d.duplicate_selected()); };
            }
            if (ImGui::MenuItem("Delete", "Del")) {
                change_ = [](Document& d) { report(d.destroy_selected()); };
            }
            ImGui::EndPopup();
        }
    }

    if (open) {
        if (depth < max_depth) {
            for (const Entity child : children) {
                draw_entity(document, child, depth + 1);
            }
        } else if (!children.empty()) {
            ImGui::TextDisabled("(deeper levels are not shown)");
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
    ImGui::PopID();
}

void HierarchyPanel::draw_name_editor(EntityId id) {
    ImGui::SameLine();
    if (focus_name_) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1.0F);
    const bool entered =
        ImGui::InputText("##name", &new_name_,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    // Clicking elsewhere accepts the name as well. Escape restores the old one first.
    if (entered || (!focus_name_ && ImGui::IsItemDeactivated())) {
        change_ = [id, name = new_name_](Document& d) { report(d.rename(id, name)); };
        renaming_ = {};
    }
    focus_name_ = false;
}

void HierarchyPanel::accept_drop(EntityId new_parent) {
    if (!ImGui::BeginDragDropTarget()) {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(payload_type)) {
        EntityId id;
        std::memcpy(&id, payload->Data, sizeof(id));
        change_ = [id, new_parent](Document& d) { report(d.reparent(id, new_parent)); };
    }
    ImGui::EndDragDropTarget();
}

} // namespace nf::editor
