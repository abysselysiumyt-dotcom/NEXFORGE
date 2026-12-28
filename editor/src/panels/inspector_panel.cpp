// SPDX-License-Identifier: Apache-2.0
#include "panels/panels.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <array>
#include <cmath>

namespace nf::editor {
namespace {

using scene::Entity;

/// A label on the left with the next widget filling the rest of the row.
void row(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetFontSize() * 5.0F);
    ImGui::SetNextItemWidth(-1.0F);
}

constexpr std::array shape_names{"Cube", "Sphere", "Plane"}; // In the order of scene::Shape.

} // namespace

void InspectorPanel::draw(Document& document) {
    if (ImGui::Begin("Inspector")) {
        const scene::Scene& scene = document.scene();
        const Entity entity = scene.find(document.selection());
        if (entity == Entity{}) {
            ImGui::TextDisabled("Select something to see its properties");
            edited_ = {};
        } else {
            // Keeps widgets of different entities apart, so that a half-typed number
            // is not applied to the next selected entity.
            ImGui::PushID(document.selection().to_string().c_str());
            edited_ = document.selection();
            if (document.selected().size() > 1) {
                ImGui::TextDisabled("%zu selected. Shown and changed here: the last one",
                                    document.selected().size());
            }
            row("Name");
            if (!ImGui::IsAnyItemActive()) {
                name_ = scene.name(entity);
            }
            ImGui::InputText("##name", &name_);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                report(document.rename(edited_, name_));
            }
            draw_transform(document, entity);
            draw_shape(document, entity);
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void InspectorPanel::draw_transform(Document& document, Entity entity) {
    ImGui::SeparatorText("Transform");
    scene::Transform transform = document.scene().local(entity);
    if (transform.rotation != degrees_rotation_) {
        constexpr float to_degrees = 1.0F / radians(1.0F);
        // Rounded, because tiny errors would be shown as "-0.0".
        const auto round = [](float angle) { return std::round(angle * 1000.0F) / 1000.0F + 0.0F; };
        const Vec3 exact = euler_from_quat(transform.rotation) * to_degrees;
        degrees_ = {round(exact.x), round(exact.y), round(exact.z)};
        degrees_rotation_ = transform.rotation;
    }

    bool changed = false;
    row("Position");
    changed |= ImGui::DragFloat3("##position", &transform.position.x, 0.02F, 0.0F, 0.0F, "%.3f");
    row("Rotation");
    if (ImGui::DragFloat3("##rotation", &degrees_.x, 0.5F, 0.0F, 0.0F, "%.1f")) {
        transform.rotation = quat_from_euler(degrees_ * radians(1.0F));
        degrees_rotation_ = transform.rotation;
        changed = true;
    }
    row("Scale");
    changed |= ImGui::DragFloat3("##scale", &transform.scale.x, 0.02F, 0.0F, 0.0F, "%.3f");
    if (changed) {
        report(document.set_transform(edited_, transform));
    }
}

void InspectorPanel::draw_shape(Document& document, Entity entity) {
    ImGui::SeparatorText("Shape");
    std::optional<scene::ShapeComponent> shape = document.scene().shape(entity);
    row("Shape");
    const auto current = shape ? static_cast<std::size_t>(shape->shape) : shape_names.size();
    if (ImGui::BeginCombo("##shape", shape ? shape_names[current] : "None")) {
        if (ImGui::Selectable("None", !shape)) {
            report(document.set_shape(edited_, std::nullopt));
        }
        for (std::size_t i = 0; i < shape_names.size(); ++i) {
            if (ImGui::Selectable(shape_names[i], i == current)) {
                scene::ShapeComponent changed = shape.value_or(scene::ShapeComponent{});
                changed.shape = static_cast<scene::Shape>(i);
                report(document.set_shape(edited_, changed));
            }
        }
        ImGui::EndCombo();
    } else if (shape) {
        // Colours are stored as linear light, but people choose them as they look.
        Vec3 colour = srgb_from_linear(shape->colour);
        row("Colour");
        if (ImGui::ColorEdit3("##colour", &colour.x)) {
            shape->colour = linear_from_srgb(colour);
            report(document.set_shape(edited_, shape));
        }
    }
}

} // namespace nf::editor
