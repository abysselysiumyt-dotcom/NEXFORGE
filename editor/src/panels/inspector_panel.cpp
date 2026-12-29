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
constexpr std::array body_names{"Fixed", "Moving"}; // In the order of scene::BodyComponent::Type.
constexpr std::array light_names{"Sun", "Lamp"};    // In the order of scene::LightComponent::Type.

/// Colours are stored as linear light, but people choose them as they look.
bool edit_colour(Vec3& linear) {
    Vec3 colour = srgb_from_linear(linear);
    row("Colour");
    if (!ImGui::ColorEdit3("##colour", &colour.x)) {
        return false;
    }
    linear = linear_from_srgb(colour);
    return true;
}

bool edit_fraction(const char* label, const char* id, float& number, const char* help) {
    row(label);
    const bool changed =
        ImGui::SliderFloat(id, &number, 0.0F, 1.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("%s", help);
    return changed;
}

} // namespace

void InspectorPanel::draw(Document& document, const ModelFiles& files) {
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
            draw_model(document, entity, files);
            draw_shape(document, entity);
            draw_body(document, entity);
            draw_light(document, entity);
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
        ImGui::PushID("shape");
        bool changed = edit_colour(shape->colour);
        changed |= edit_fraction("Metallic", "##metallic", shape->metallic,
                                 "0 for plastic, wood or stone, 1 for metals");
        changed |= edit_fraction("Roughness", "##roughness", shape->roughness,
                                 "0 is like a mirror, 1 is like chalk");
        row("Glow");
        changed |= ImGui::DragFloat("##glow", &shape->glow, 0.02F, 0.0F, 1000.0F, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Shines by itself. It does not light up other things.");
        ImGui::PopID();
        if (changed) {
            report(document.set_shape(edited_, shape));
        }
    }
}

void InspectorPanel::draw_body(Document& document, Entity entity) {
    ImGui::SeparatorText("Physics");
    scene::Components components = document.scene().components(entity);
    std::optional<scene::BodyComponent>& body = components.body;
    bool changed = false;
    row("Physics");
    const auto current = body ? static_cast<std::size_t>(body->type) : body_names.size();
    const bool open = ImGui::BeginCombo("##body", body ? body_names[current] : "None");
    if (!open) {
        ImGui::SetItemTooltip("Fixed: others collide with it\n"
                              "Moving: falls and is pushed around\n"
                              "None: others pass through it");
    }
    if (open) {
        if (ImGui::Selectable("None", !body)) {
            body.reset();
            changed = true;
        }
        for (std::size_t i = 0; i < body_names.size(); ++i) {
            if (ImGui::Selectable(body_names[i], i == current)) {
                scene::BodyComponent chosen = body.value_or(scene::BodyComponent{});
                chosen.type = static_cast<scene::BodyComponent::Type>(i);
                body = chosen;
                changed = true;
            }
        }
        ImGui::EndCombo();
    } else if (body) {
        if (body->type == scene::BodyComponent::Type::Moving) {
            row("Mass");
            changed |= ImGui::DragFloat("##mass", &body->mass, 0.05F, 0.001F, 1.0e6F, "%.3f kg",
                                        ImGuiSliderFlags_AlwaysClamp);
        }
        changed |= edit_fraction("Friction", "##friction", body->friction,
                                 "0 is like ice, 1 is like rubber");
        changed |= edit_fraction("Bounce", "##bounce", body->bounce,
                                 "0 stays down, 1 bounces back as high as it fell");
    }
    if (changed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_light(Document& document, Entity entity) {
    ImGui::SeparatorText("Light");
    scene::Components components = document.scene().components(entity);
    std::optional<scene::LightComponent>& light = components.light;
    bool changed = false;
    row("Light");
    const auto current = light ? static_cast<std::size_t>(light->type) : light_names.size();
    if (ImGui::BeginCombo("##light", light ? light_names[current] : "None")) {
        if (ImGui::Selectable("None", !light)) {
            light.reset();
            changed = true;
        }
        for (std::size_t i = 0; i < light_names.size(); ++i) {
            if (ImGui::Selectable(light_names[i], i == current)) {
                scene::LightComponent chosen = light.value_or(scene::LightComponent{});
                chosen.type = static_cast<scene::LightComponent::Type>(i);
                light = chosen;
                changed = true;
            }
        }
        ImGui::EndCombo();
    } else if (light) {
        ImGui::PushID("light");
        changed |= edit_colour(light->colour);
        row("Strength");
        changed |= ImGui::DragFloat("##strength", &light->strength, 0.02F, 0.0F, 100000.0F, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp);
        ImGui::PopID();
        if (light->type == scene::LightComponent::Type::Directional) {
            ImGui::TextDisabled("Turn it to change where it shines.");
        }
    }
    if (changed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_model(Document& document, Entity entity, const ModelFiles& files) {
    scene::Components components = document.scene().components(entity);
    if (!components.model) {
        return; // Models come from the Files panel, so there is nothing to choose here.
    }
    ImGui::SeparatorText("Model");
    const AssetId id = components.model->model;
    const ModelCache::Model* model = files.models.get(id);
    const auto path = files.library != nullptr ? files.library->find(id) : std::nullopt;
    row("File");
    ImGui::TextUnformatted(path ? display_path(path->filename()).c_str() : "Missing");
    if (model != nullptr) {
        std::size_t triangles = 0;
        for (const model::Part& part : model->data.parts) {
            triangles += model->data.meshes[part.mesh].indices.size() / 3;
        }
        const Vec3 size = model->data.bounds.max - model->data.bounds.min;
        row("Size");
        ImGui::Text("%.2f x %.2f x %.2f m", static_cast<double>(size.x),
                    static_cast<double>(size.y), static_cast<double>(size.z));
        row("Triangles");
        ImGui::Text("%zu", triangles);
        for (const std::string& warning : model->data.warnings) {
            ImGui::PushStyleColor(ImGuiCol_Text, {1.0F, 0.8F, 0.35F, 1.0F});
            ImGui::TextWrapped("%s", warning.c_str());
            ImGui::PopStyleColor();
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, {1.0F, 0.45F, 0.4F, 1.0F});
        ImGui::TextWrapped("%s", files.models.problem(id).c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::Button("Remove model")) {
        components.model.reset();
        report(document.set_components(edited_, components));
    }
}

} // namespace nf::editor
