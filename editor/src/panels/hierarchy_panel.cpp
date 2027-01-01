// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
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

/// A symbol for what an entity mainly is.
const char* icon_of(const scene::Components& components) {
    if (components.bone) {
        return icon::bone;
    }
    if (components.model) {
        return icon::model;
    }
    if (components.light) {
        switch (components.light->type) {
        case scene::LightComponent::Type::Point:
            return icon::lamp;
        case scene::LightComponent::Type::Moon:
            return icon::moon;
        case scene::LightComponent::Type::Directional:
            return icon::sun;
        }
    }
    if (components.sky) {
        return icon::sky;
    }
    if (components.clouds) {
        return icon::clouds;
    }
    if (components.fog) {
        return icon::fog;
    }
    if (components.water) {
        return icon::water;
    }
    if (components.particles || components.effect) {
        return icon::fire;
    }
    if (components.shape) {
        switch (components.shape->shape) {
        case scene::Shape::Cube:
            return icon::cube;
        case scene::Shape::Sphere:
            return icon::sphere;
        case scene::Shape::Plane:
            return icon::plane;
        case scene::Shape::Custom:
            return icon::shape;
        }
    }
    return icon::group;
}

bool contains_ignoring_case(const std::string& text, const std::string& part) {
    const auto lower = [](unsigned char c) { return std::tolower(c); };
    return !std::ranges::search(text, part, {}, lower, lower).empty();
}

/// Moves a new shape to the side, so that it does not appear inside another one.
void find_free_place(const scene::Scene& scene, scene::Transform& place) {
    const auto taken = [&] {
        return std::ranges::any_of(scene.children({}), [&](Entity entity) {
            const auto& other = scene.shape(entity);
            const Vec3 offset = scene.local(entity).position - place.position;
            return other && other->shape != scene::Shape::Plane && std::abs(offset.x) < 1.2F &&
                   std::abs(offset.y) < 1.2F && std::abs(offset.z) < 1.2F;
        });
    };
    while (taken() && place.position.x < 1000.0F) {
        place.position.x += 1.5F;
    }
}

} // namespace

void report(const Status& status) {
    if (!status) {
        log::error("studio", status.error());
    }
}

const char* icon_of(scene::Effect effect) {
    using enum scene::Effect;
    switch (effect) {
    case Fire:
        return icon::fire;
    case Explosion:
        return icon::bomb;
    case Smoke:
        return icon::smoke;
    case Sparks:
        return icon::spark;
    case Fountain:
        return icon::drops;
    case Rain:
        return icon::rain;
    case Snow:
        return icon::snow;
    case Magic:
        return icon::magic_dust;
    case Fireflies:
        return icon::flies;
    case Fireworks:
        return icon::fireworks;
    case Tornado:
        return icon::tornado;
    case Portal:
        return icon::ring;
    }
    return icon::fire;
}

std::optional<NewEntity> draw_create_items() {
    static constexpr Vec3 grey{0.6F, 0.6F, 0.6F};
    const auto shape = [](scene::Shape kind) {
        scene::Components components;
        components.shape = scene::ShapeComponent{kind, grey};
        components.body = scene::BodyComponent{}; // Solid, but stays where it is put.
        return components;
    };
    scene::Components sun;
    sun.light = scene::LightComponent{scene::LightComponent::Type::Directional};
    scene::Components lamp;
    lamp.light =
        scene::LightComponent{scene::LightComponent::Type::Point, {1.0F, 0.9F, 0.75F}, 3.0F};
    scene::Components moon;
    moon.light =
        scene::LightComponent{scene::LightComponent::Type::Moon, {0.62F, 0.76F, 1.0F}, 0.4F};
    scene::Components clouds;
    clouds.clouds = scene::CloudsComponent{};
    scene::Components fog;
    fog.fog = scene::FogComponent{};
    const Quat from_the_side = quat_from_euler({radians(-50.0F), radians(30.0F), 0.0F});

    std::optional<NewEntity> chosen;
    const auto item = [&chosen](NewEntity what) {
        const std::string label = std::string(icon_of(what.components)) + "   " + what.name;
        if (ImGui::MenuItem(label.c_str())) {
            chosen = std::move(what);
        }
    };
    item({"Cube", shape(scene::Shape::Cube), {{0.0F, 0.5F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}});
    item({"Sphere", shape(scene::Shape::Sphere), {{0.0F, 0.5F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}});
    item({"Plane", shape(scene::Shape::Plane), {}});
    const auto modeled = [&](geometry::PolyMesh (*make)(), const char* symbol, const char* name,
                             float height) {
        const std::string label = std::string(symbol) + "   " + name;
        if (ImGui::MenuItem(label.c_str())) {
            scene::Components components = shape(scene::Shape::Custom);
            components.shape->mesh = scene::MeshRef(make());
            components.shape->smooth = true;
            chosen = NewEntity{name, components, {{0.0F, height, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}};
        }
    };
    modeled([] { return geometry::poly_cylinder(); }, icon::cylinder, "Cylinder", 0.5F);
    modeled([] { return geometry::poly_cone(); }, icon::cone, "Cone", 0.5F);
    modeled([] { return geometry::poly_ring(); }, icon::ring, "Ring", 0.14F);
    ImGui::Separator();
    const std::string whole_sky = std::string(icon::sky) + "   Sky";
    if (ImGui::MenuItem(whole_sky.c_str())) {
        chosen = NewEntity{"Sky", {}, {}, true};
    }
    ImGui::SetItemTooltip("With a sun, a moon, clouds and fog");
    item({"Sun", sun, {{-1.5F, 2.2F, 0.0F}, from_the_side, {1.0F, 1.0F, 1.0F}}});
    item({"Moon", moon, {{1.5F, 2.2F, 0.0F}, from_the_side, {1.0F, 1.0F, 1.0F}}});
    item({"Clouds", clouds, {}});
    item({"Fog", fog, {}});
    item({"Lamp", lamp, {{1.0F, 2.0F, 1.5F}, {}, {1.0F, 1.0F, 1.0F}}});
    ImGui::Separator();
    if (ImGui::BeginMenu((std::string(icon::fire) + "   Effect").c_str())) {
        for (const scene::Effect effect : scene::all_effects) {
            const std::string label = std::string(icon_of(effect)) + "   " + scene::name_of(effect);
            if (ImGui::MenuItem(label.c_str())) {
                chosen = NewEntity{};
                chosen->effect = effect;
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu((std::string(icon::water) + "   Water").c_str())) {
        static constexpr std::array help{"With walls and a floor, filled with water",
                                         "60 x 60 m. Its scale changes the size and the depth",
                                         "Reaches the horizon on all sides"};
        for (const scene::WaterKind kind : scene::all_water_kinds) {
            const std::string label = std::string(icon::water) + "   " + scene::name_of(kind);
            if (ImGui::MenuItem(label.c_str())) {
                chosen = NewEntity{};
                chosen->water = kind;
            }
            ImGui::SetItemTooltip("%s", help.at(static_cast<std::size_t>(kind)));
        }
        ImGui::EndMenu();
    }
    item({"Empty", {}, {}});
    return chosen;
}

void create(Document& document, NewEntity what, EntityId parent) {
    if (what.whole_sky) {
        document.create_sky();
        return;
    }
    if (what.effect) {
        document.create_effect(*what.effect, {});
        return;
    }
    if (what.water) {
        // Lakes and seas a little below the ground, so that it looks out of them.
        const Vec3 place = *what.water == scene::WaterKind::Pool   ? Vec3{0.0F, 0.0F, -6.0F}
                           : *what.water == scene::WaterKind::Lake ? Vec3{0.0F, -0.25F, 0.0F}
                                                                   : Vec3{0.0F, -0.5F, 0.0F};
        document.create_water(*what.water, place);
        return;
    }
    const auto& shape = what.components.shape;
    if (parent.valid()) {
        what.place.position = {};
    } else if (shape && shape->shape != scene::Shape::Plane) {
        find_free_place(document.scene(), what.place);
    }
    if (const auto created = document.create(what.name, what.components, parent, what.place);
        !created) {
        report(created.error());
    }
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
        const float button = ui::px(28.0F);
        ui::search_field("##search", search_, "Search", -button - ImGui::GetStyle().ItemSpacing.x);
        ImGui::SameLine();
        if (ui::icon_button(
                {.icon = icon::add, .id = "create", .help = "Create", .active = true})) {
            ImGui::OpenPopup("create menu");
        }
        if (ImGui::BeginPopup("create menu")) {
            if (auto chosen = draw_create_items()) {
                create(document, std::move(*chosen), {});
            }
            ImGui::EndPopup();
        }

        if (ImGui::BeginChild("tree")) {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                                {ImGui::GetStyle().ItemSpacing.x, ui::px(1.0F)});
            if (search_.empty()) {
                for (const Entity entity : document.scene().children({})) {
                    draw_entity(document, entity, 0);
                }
            } else {
                draw_matches(document);
            }
            ImGui::PopStyleVar();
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
                if (auto chosen = draw_create_items()) {
                    create(document, std::move(*chosen), {});
                }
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

void HierarchyPanel::draw_matches(Document& document) {
    const scene::Scene& scene = document.scene();
    int found = 0;
    scene.visit([&](Entity entity, const Mat4&) {
        if (!contains_ignoring_case(scene.name(entity), search_)) {
            return;
        }
        const EntityId id = scene.id(entity);
        ImGui::PushID(++found);
        const std::string label = std::string(icon_of(scene.components(entity))) + "   " +
                                  scene.name(entity) + "###match";
        if (ImGui::Selectable(label.c_str(), document.is_selected(id), 0,
                              {0.0F, ImGui::GetTextLineHeight() + ui::px(7.0F)})) {
            document.select(id);
        }
        ImGui::PopID();
    });
    if (found == 0) {
        ImGui::TextDisabled("Nothing has this name");
    }
}

void HierarchyPanel::draw_entity(Document& document, Entity entity, int depth) {
    const scene::Scene& scene = document.scene();
    const EntityId id = scene.id(entity);
    const auto children = scene.children(entity);
    ImGui::PushID(static_cast<int>(id.low));
    ImGui::PushID(static_cast<int>(id.high));

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen |
                               ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_OpenOnArrow |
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
    const scene::Components& components = scene.components(entity);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {ui::px(4.0F), ui::px(4.0F)});
    const bool open = ImGui::TreeNodeEx("node", flags, "%s   %s", icon_of(components), label);
    ImGui::PopStyleVar();
    // Small symbols on the right for what cannot be seen in the viewport.
    float edge = ImGui::GetItemRectMax().x - ui::px(20.0F);
    const float line = ImGui::GetItemRectMin().y + ui::px(4.0F);
    const auto badge = [&](const char* symbol, ImVec4 tint) {
        ImGui::GetWindowDrawList()->AddText({edge, line}, ui::packed(ui::faded(tint, 0.8F)),
                                            symbol);
        edge -= ui::px(20.0F);
    };
    if (components.animation && !renaming) {
        badge(icon::film, ui::colour::key);
    }
    if (components.body && components.body->type == scene::BodyComponent::Type::Moving &&
        !renaming) {
        badge(icon::physics, ui::colour::quiet);
    }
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
                if (auto chosen = draw_create_items()) {
                    // Not right away: the tree must not change while it is drawn.
                    change_ = [parent = id, what = std::move(*chosen)](Document& d) {
                        create(d, what, parent);
                    };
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
    ImGui::SetNextItemWidth(-ui::px(4.0F));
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
