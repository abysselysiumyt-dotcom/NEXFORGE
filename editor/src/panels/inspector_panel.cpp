// SPDX-License-Identifier: Apache-2.0
#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/sky.hpp"
#include "panels/materials_panel.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>

namespace nf::editor {
namespace {

using scene::Entity;

using ui::row;

/// In the order of scene::Shape. A modeled one is none of them.
constexpr std::array shape_names{"Cube", "Sphere", "Plane"};
constexpr std::array body_names{"Fixed", "Moving"}; // In the order of scene::BodyComponent::Type.
constexpr std::array light_names{"Sun", "Lamp",
                                 "Moon"}; // In the order of scene::LightComponent::Type.

/// Colours are stored as linear light, but people choose them as they look.
bool edit_colour(Vec3& linear) {
    Vec3 colour = srgb_from_linear(linear);
    row("Colour");
    if (!ImGui::ColorEdit3("##colour", &colour.x,
                           ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB)) {
        return false;
    }
    linear = linear_from_srgb(colour);
    return true;
}

/// A slider from 0 to 1 whose filled part shows the value.
/// Chooses a mass by what something is made of, and says whether it floats.
bool draw_matter(scene::BodyComponent& body, float volume) {
    struct Matter {
        const char* name;
        float density; ///< In kilograms per cubic metre.
    };
    static constexpr std::array matters{Matter{"Foam", 50.0F}, Matter{"Wood", 600.0F},
                                        Matter{"Ice", 917.0F}, Matter{"Stone", 2600.0F},
                                        Matter{"Metal", 7800.0F}};
    bool changed = false;
    row("Made of");
    const auto same = std::ranges::find_if(matters, [&](const Matter& matter) {
        return std::abs(body.mass / volume - matter.density) < matter.density * 0.005F;
    });
    if (ImGui::BeginCombo("##matter", same != matters.end() ? same->name : "Something else")) {
        for (const Matter& matter : matters) {
            if (ImGui::Selectable(matter.name)) {
                body.mass = std::clamp(matter.density * volume, 0.001F, 1.0e6F);
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Works out the mass from the size");
    const float part = body.mass / volume / 1000.0F;
    row("In water");
    ImGui::AlignTextToFramePadding();
    if (part < 1.0F) {
        ImGui::TextDisabled("Floats, %.0f%% below", std::max(part * 100.0F, 5.0F));
    } else {
        ImGui::TextDisabled("Sinks");
    }
    return changed;
}

bool edit_fraction(const char* label, const char* id, float& number, const char* help) {
    row(label);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4{0.0F, 0.0F, 0.0F, 0.0F});
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4{0.0F, 0.0F, 0.0F, 0.0F});
    const float before = number;
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const ImVec2 size{ImGui::CalcItemWidth(), ImGui::GetFrameHeight()};
    const bool changed =
        ImGui::SliderFloat(id, &number, 0.0F, 1.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopStyleColor(2);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.PushClipRect(low, {low.x + size.x * before, low.y + size.y}, true);
    list.AddRectFilled(low, {low.x + size.x, low.y + size.y},
                       ui::packed(ui::faded(ui::colour::accent, 0.28F)),
                       ImGui::GetStyle().FrameRounding);
    list.PopClipRect();
    ImGui::SetItemTooltip("%s", help);
    return changed;
}

/// A choice between a few words, side by side.
template <std::size_t Count>
std::optional<std::size_t> choose(const std::array<const char*, Count>& names,
                                  std::size_t current) {
    std::optional<std::size_t> chosen;
    const float gap = ui::px(3.0F);
    const float width = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(Count - 1)) /
                        static_cast<float>(Count);
    for (std::size_t i = 0; i < Count; ++i) {
        if (i > 0) {
            ImGui::SameLine(0.0F, gap);
        }
        const bool active = i == current;
        ImGui::PushStyleColor(ImGuiCol_Button,
                              active ? ui::faded(ui::colour::accent, 0.30F) : ui::colour::field);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? ui::colour::text : ui::colour::quiet);
        if (ImGui::Button(names.at(i), {width, 0.0F}) && !active) {
            chosen = i;
        }
        ImGui::PopStyleColor(2);
    }
    return chosen;
}

/// Says whether a channel is animated, and adds or removes its key at the playhead.
void key_button(Document& document, scene::EntityId id, scene::Channel channel) {
    const scene::Scene& scene = document.scene();
    const auto& animation = scene.components(scene.find(id)).animation;
    const bool animated = animation && animation->animates(channel);
    const bool here = animated && animation->easing(channel, document.time()).has_value();
    ImGui::SameLine(0.0F, ui::px(4.0F));
    const std::string name = "key" + std::to_string(static_cast<int>(channel));
    const float size = ImGui::GetFrameHeight() * 15.0F / ImGui::GetFontSize();
    const bool pressed =
        ui::icon_button({.icon = icon::key,
                         .id = name.c_str(),
                         .help = here       ? "Remove the key at the playhead"
                                 : animated ? "Animated. Add a key at the playhead"
                                            : "Animate this: add a key at the playhead",
                         .active = animated,
                         .active_colour = ui::colour::key,
                         .size = size});
    if (here) { // Filled.
        const ImVec2 low = ImGui::GetItemRectMin();
        const ImVec2 high = ImGui::GetItemRectMax();
        const ImVec2 c{(low.x + high.x) * 0.5F, (low.y + high.y) * 0.5F};
        const float r = ui::px(4.5F);
        ImGui::GetWindowDrawList()->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r},
                                                  {c.x - r, c.y}, ui::packed(ui::colour::key));
    }
    if (!pressed) {
        return;
    }
    if (here) {
        scene::AnimationComponent changed = *animation;
        changed.remove_key(channel, document.time());
        report(document.set_animations({{id, std::move(changed)}}, "Delete key"));
    } else {
        report(document.add_keys({id}, {channel}));
    }
}

} // namespace

void InspectorPanel::draw(Document& document, const ModelFiles& files, ViewportPanel& viewport) {
    if (ImGui::Begin("Inspector")) {
        const scene::Scene& scene = document.scene();
        const Entity entity = scene.find(document.selection());
        if (entity == Entity{}) {
            ui::empty_note(icon::cursor, "Select something to see and change its properties");
            edited_ = {};
        } else {
            // Keeps widgets of different entities apart, so that a half-typed number
            // is not applied to the next selected entity.
            ImGui::PushID(document.selection().to_string().c_str());
            edited_ = document.selection();
            if (!ImGui::IsAnyItemActive()) {
                name_ = scene.name(entity);
            }
            ImGui::PushFont(ui::bold(), 0.0F);
            ImGui::SetNextItemWidth(-0.001F);
            ImGui::InputText("##name", &name_);
            ImGui::PopFont();
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                report(document.rename(edited_, name_));
            }
            if (document.selected().size() > 1) {
                ImGui::PushTextWrapPos(0.0F);
                ImGui::TextDisabled("%zu objects are selected. This is the last one, and only it "
                                    "is changed here.",
                                    document.selected().size());
                ImGui::PopTextWrapPos();
            }
            draw_transform(document, entity);
            // Each asks again what is there, since the one before may have changed it.
            draw_model(document, entity, files);
            draw_shape(document, entity, files, viewport);
            draw_light(document, entity);
            draw_sky(document, entity);
            draw_particles(document, entity, files);
            draw_water(document, entity);
            draw_body(document, entity);
            draw_bones(document, entity);
            draw_add_button(document, entity);
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void InspectorPanel::draw_transform(Document& document, Entity entity) {
    if (!ui::begin_card(icon::transform, "Transform")) {
        return;
    }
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
    const float key = ImGui::GetFrameHeight() + ui::px(4.0F);
    row("Position");
    changed |= ui::edit_vector("position", transform.position, 0.02F, "%.2f", key);
    key_button(document, edited_, scene::Channel::Position);
    row("Rotation");
    if (ui::edit_vector("rotation", degrees_, 0.5F, "%.1f", key)) {
        transform.rotation = quat_from_euler(degrees_ * radians(1.0F));
        degrees_rotation_ = transform.rotation;
        changed = true;
    }
    key_button(document, edited_, scene::Channel::Rotation);
    row("Scale");
    changed |= ui::edit_vector("scale", transform.scale, 0.02F, "%.2f", key);
    key_button(document, edited_, scene::Channel::Scale);
    if (changed) {
        report(document.set_transform(edited_, transform));
    }
    ui::end_card();
}

void InspectorPanel::draw_material_choice(const std::optional<AssetId>& material,
                                          const ModelFiles& files) {
    row("Material", material ? ui::px(34.0F) : 0.0F);
    if (files.library == nullptr) {
        ImGui::TextDisabled("Needs a project");
        return;
    }
    using Kind = MaterialWish::Kind;
    const auto path = material ? files.library->find(*material) : std::nullopt;
    const std::string name = path ? display_path(path->stem()) : material ? "Missing" : "None";
    if (ImGui::BeginCombo("##material", name.c_str())) {
        if (ImGui::Selectable("New...")) {
            material_wish_ = MaterialWish{Kind::New, edited_};
        }
        if (ImGui::Selectable("None", !material)) {
            material_wish_ = MaterialWish{Kind::None, edited_};
        }
        ImGui::Separator();
        for (const std::filesystem::path& file : files.library->materials()) {
            if (ImGui::Selectable(display_path(file.stem()).c_str(), path == file)) {
                material_wish_ = MaterialWish{Kind::Use, edited_, file};
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(material_payload)) {
            material_wish_ =
                MaterialWish{Kind::Use, edited_,
                             path_from_utf8({static_cast<const char*>(payload->Data),
                                             static_cast<std::size_t>(payload->DataSize)})};
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::SetItemTooltip("Made of nodes, in the tab Materials. Or drag one here");
    if (material) {
        ImGui::SameLine();
        if (ui::icon_button({.icon = icon::rename,
                             .id = "edit material",
                             .help = "Opens it in the tab Materials",
                             .enabled = path.has_value(),
                             .size = 24.0F})) {
            material_wish_ = MaterialWish{Kind::Edit, edited_};
        }
        if (const std::string problem = files.materials.problem(*material); !problem.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::error);
            ImGui::TextWrapped("%s", problem.c_str());
            ImGui::PopStyleColor();
        }
    }
}

void InspectorPanel::draw_shape(Document& document, Entity entity, const ModelFiles& files,
                                ViewportPanel& viewport) {
    std::optional<scene::ShapeComponent> shape = document.scene().shape(entity);
    if (!shape) {
        return;
    }
    bool removed = false;
    const bool open = ui::begin_card(icon::shape, "Shape", &removed);
    if (open) {
        bool changed = false;
        if (shape->shape == scene::Shape::Custom && shape->mesh) {
            row("Mesh");
            ImGui::Text("%zu points, %zu faces", shape->mesh->points.size(),
                        shape->mesh->faces.size());
            row("Smooth");
            ImGui::BeginDisabled(shape->rounding > 0); // That is always smooth.
            bool smooth = shape->smooth || shape->rounding > 0;
            if (ImGui::Checkbox("##smooth", &smooth)) {
                shape->smooth = smooth;
                changed = true;
            }
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Edges look round, unless they are sharp");
            row("Rounding");
            changed |= ImGui::SliderInt("##rounding", &shape->rounding, 0, scene::max_rounding,
                                        "%d", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("Draws the shape rounder and finer. What you model stays "
                                  "simple. Each step has four times as many faces");
        } else {
            row("Form");
            if (const auto chosen = choose(shape_names, static_cast<std::size_t>(shape->shape))) {
                shape->shape = static_cast<scene::Shape>(*chosen);
                changed = true;
            }
        }
        const bool modeling = viewport.modeling();
        if (ui::text_button(modeling ? icon::check : icon::modeling,
                            modeling ? "Done modeling" : "Model",
                            "Change points, edges and faces. Key: Tab", modeling, -0.001F)) {
            viewport.toggle_modeling(document);
        }
        draw_material_choice(shape->material, files);
        changed |= edit_colour(shape->colour);
        // The nodes say everything else.
        ImGui::BeginDisabled(shape->material.has_value());
        changed |= edit_fraction("Metallic", "##metallic", shape->metallic,
                                 "0 for plastic, wood or stone, 1 for metals");
        changed |= edit_fraction("Roughness", "##roughness", shape->roughness,
                                 "0 is like a mirror, 1 is like chalk");
        row("Glow");
        changed |= ImGui::DragFloat("##glow", &shape->glow, 0.02F, 0.0F, 1000.0F, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Shines by itself. It does not light up other things.");
        ImGui::EndDisabled();
        if (changed) {
            report(document.set_shape(edited_, shape));
        }
        ui::end_card();
    }
    if (removed) {
        report(document.set_shape(edited_, std::nullopt));
    }
}

void InspectorPanel::draw_body(Document& document, Entity entity) {
    scene::Components components = document.scene().components(entity);
    std::optional<scene::BodyComponent>& body = components.body;
    if (!body) {
        return;
    }
    bool removed = false;
    bool changed = false;
    if (ui::begin_card(icon::physics, "Physics", &removed)) {
        row("Kind");
        if (const auto chosen = choose(body_names, static_cast<std::size_t>(body->type))) {
            body->type = static_cast<scene::BodyComponent::Type>(*chosen);
            changed = true;
        }
        if (body->type == scene::BodyComponent::Type::Moving) {
            row("Mass");
            changed |= ImGui::DragFloat("##mass", &body->mass, 0.05F, 0.001F, 1.0e6F, "%.2f kg",
                                        ImGuiSliderFlags_AlwaysClamp);
            const float volume =
                components.shape
                    ? scene::volume_of(*components.shape, document.scene().world_matrix(entity))
                    : 0.0F;
            if (volume > 1e-6F) {
                changed |= draw_matter(*body, volume);
            }
        }
        changed |= edit_fraction("Friction", "##friction", body->friction,
                                 "0 is like ice, 1 is like rubber");
        changed |= edit_fraction("Bounce", "##bounce", body->bounce,
                                 "0 stays down, 1 bounces back as high as it fell");
        if (components.animation && body->type == scene::BodyComponent::Type::Moving) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::warning);
            ImGui::TextWrapped("Moving things follow physics when played, not their animation.");
            ImGui::PopStyleColor();
            if (ImGui::Button("Follow the animation")) {
                body->type = scene::BodyComponent::Type::Fixed;
                changed = true;
            }
            ImGui::SetItemTooltip("Makes it Fixed: it moves like a lift, and pushes others");
        }
        ui::end_card();
    }
    if (removed) {
        body.reset();
    }
    if (changed || removed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_light(Document& document, Entity entity) {
    scene::Components components = document.scene().components(entity);
    std::optional<scene::LightComponent>& light = components.light;
    if (!light) {
        return;
    }
    bool removed = false;
    bool changed = false;
    if (ui::begin_card(light->type == scene::LightComponent::Type::Moon ? icon::moon : icon::sun,
                       "Light", &removed)) {
        row("Kind");
        if (const auto chosen = choose(light_names, static_cast<std::size_t>(light->type))) {
            light->type = static_cast<scene::LightComponent::Type>(*chosen);
            changed = true;
        }
        changed |= edit_colour(light->colour);
        row("Strength");
        changed |= ImGui::DragFloat("##strength", &light->strength, 0.02F, 0.0F, 100000.0F, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp);
        if (light->type != scene::LightComponent::Type::Point) {
            row("Shadows");
            changed |= ImGui::Checkbox("##shadows", &light->shadows);
            ImGui::SetItemTooltip("Only the strongest sun or moon throws shadows");
            ImGui::TextDisabled("Turn it to change where it shines.");
        }
        ui::end_card();
    }
    if (removed) {
        light.reset();
    }
    if (changed || removed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_sky(Document& document, Entity entity) {
    scene::Components components = document.scene().components(entity);
    bool changed = false;
    const auto drag = [&changed](const char* label, const char* id, float& number, float speed,
                                 float low, float high, const char* format, const char* help) {
        row(label);
        changed |=
            ImGui::DragFloat(id, &number, speed, low, high, format, ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("%s", help);
    };
    if (auto& sky = components.sky) {
        bool removed = false;
        if (ui::begin_card(icon::sky, "Sky", &removed)) {
            const scene::Transform before = document.scene().local(entity);
            float hours = scene::time_of_day(before.rotation);
            const int minutes = static_cast<int>(std::lround(hours * 60.0F)) % (24 * 60);
            // Without a number in the format, the text is shown as it is.
            const std::string clock = std::format("{:02}:{:02}", minutes / 60, minutes % 60);
            row("Time of day");
            if (ImGui::SliderFloat("##time", &hours, 0.0F, 23.99F, clock.c_str(),
                                   ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
                scene::Transform turned = before;
                turned.rotation = scene::sky_rotation(hours);
                report(document.set_transform(edited_, turned));
            }
            ImGui::SetItemTooltip("Turns the sky. The sun is highest at 12:00 and sets at 18:00");
            drag("Brightness", "##brightness", sky->brightness, 0.01F, 0.0F, 1000.0F, "%.2f",
                 "Of the sky alone, without the sun");
            drag("Stars", "##stars", sky->stars, 0.01F, 0.0F, 1000.0F, "%.2f",
                 "How bright the stars are at night");
            ui::end_card();
        }
        if (removed) {
            sky.reset();
            changed = true;
        }
    }
    const auto needs_sky = [&document] {
        bool found = false;
        document.scene().visit([&](Entity other, const Mat4&) {
            found |= document.scene().components(other).sky.has_value();
        });
        if (!found) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::warning);
            ImGui::TextWrapped("Clouds only show when the scene has a Sky.");
            ImGui::PopStyleColor();
        }
    };
    if (auto& clouds = components.clouds) {
        bool removed = false;
        if (ui::begin_card(icon::clouds, "Clouds", &removed)) {
            changed |= edit_fraction("Coverage", "##coverage", clouds->coverage,
                                     "0 is a clear sky, 1 is covered");
            drag("Density", "##density", clouds->density, 0.01F, 0.0F, 10.0F, "%.2f",
                 "How little light gets through");
            drag("Height", "##height", clouds->height, 10.0F, 100.0F, 20000.0F, "%.0f m",
                 "Where the clouds begin");
            drag("Thickness", "##thickness", clouds->thickness, 10.0F, 100.0F, 10000.0F, "%.0f m",
                 "How far up they reach from there");
            drag("Wind", "##wind", clouds->wind, 0.2F, 0.0F, 1000.0F, "%.0f m/s",
                 "Moves the clouds when the scene is played");
            drag("Direction", "##direction", clouds->wind_direction, 1.0F, -360.0F, 360.0F,
                 "%.0f\xC2\xB0", "Where the wind blows to");
            changed |= edit_fraction("Shadows", "##cloud shadows", clouds->shadows,
                                     "How dark their shadows on the ground are. One can cover "
                                     "the whole scene");
            needs_sky();
            ui::end_card();
        }
        if (removed) {
            clouds.reset();
            changed = true;
        }
    }
    if (auto& fog = components.fog) {
        bool removed = false;
        if (ui::begin_card(icon::fog, "Fog", &removed)) {
            changed |= edit_colour(fog->colour);
            row("Density");
            changed |=
                ImGui::SliderFloat("##fog", &fog->density, 0.0F, 0.5F, "%.4f",
                                   ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("0 is clear air, 0.01 is mist, 0.1 is thick fog");
            drag("Height", "##fog height", fog->height, 0.5F, 0.1F, 100000.0F, "%.1f m",
                 "Where only a third of the fog is left");
            ui::end_card();
        }
        if (removed) {
            fog.reset();
            changed = true;
        }
    }
    if (changed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_model(Document& document, Entity entity, const ModelFiles& files) {
    scene::Components components = document.scene().components(entity);
    if (!components.model) {
        return;
    }
    const AssetId id = components.model->model;
    const ModelCache::Model* model = files.models.get(id);
    const auto path = files.library != nullptr ? files.library->find(id) : std::nullopt;
    bool removed = false;
    if (ui::begin_card(icon::model, "Model", &removed)) {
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
            draw_material_choice(components.model->material, files);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::warning);
            for (const std::string& warning : model->data.warnings) {
                ImGui::TextWrapped("%s", warning.c_str());
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::error);
            ImGui::TextWrapped("%s", files.models.problem(id).c_str());
        }
        ImGui::PopStyleColor();
        ui::end_card();
    }
    if (removed) {
        components.model.reset();
        report(document.set_components(edited_, components));
    }
}

bool InspectorPanel::draw_picture_choice(const scene::ParticlesComponent& particles,
                                         const ModelFiles& files) {
    row("Picture");
    if (files.library == nullptr) {
        ImGui::TextDisabled("Needs a project");
        return false;
    }
    const auto path = particles.picture ? files.library->find(*particles.picture) : std::nullopt;
    const std::string name = path                ? display_path(path->filename())
                             : particles.picture ? "Missing"
                                                 : "None";
    bool removed = false;
    if (ImGui::BeginCombo("##picture", name.c_str())) {
        if (ImGui::Selectable("Import...")) {
            picture_wish_ = PictureWish{edited_, {}};
        }
        ImGui::BeginDisabled(!particles.picture);
        removed = ImGui::Selectable("None");
        ImGui::EndDisabled();
        ImGui::Separator();
        for (const std::filesystem::path& file : files.library->pictures()) {
            if (ImGui::Selectable(display_path(file.filename()).c_str(), path == file)) {
                picture_wish_ = PictureWish{edited_, file};
            }
        }
        ImGui::EndCombo();
    }
    if (particles.picture) {
        if (const PictureCache::Picture* picture = files.pictures.get(*particles.picture)) {
            const float height = ui::px(72.0F);
            const float shape =
                static_cast<float>(picture->size.width) / static_cast<float>(picture->size.height);
            const float width =
                std::min(height * shape, std::max(ImGui::GetContentRegionAvail().x, 1.0F));
            row("");
            const ImVec2 low = ImGui::GetCursorScreenPos();
            const ImVec2 high{low.x + width, low.y + width / shape};
            ImGui::GetWindowDrawList()->AddRectFilled(low, high, IM_COL32(70, 74, 84, 255));
            ImGui::Image(ImTextureRef(ImGuiLayer::texture_id(picture->texture)),
                         {width, width / shape});
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::error);
            ImGui::TextWrapped("%s", files.pictures.problem(*particles.picture).c_str());
            ImGui::PopStyleColor();
        }
    }
    return removed;
}

void InspectorPanel::draw_particles(Document& document, Entity entity, const ModelFiles& files) {
    using P = scene::ParticlesComponent;
    scene::Components components = document.scene().components(entity);
    if (!components.particles) {
        return;
    }
    P& particles = *components.particles;
    bool removed = false;
    bool changed = false;
    const auto number = [&](const char* label, float P::*value, float speed, const char* format,
                            const char* help) {
        const auto known =
            std::ranges::find(scene::particle_numbers(), value, &scene::ParticleNumber::value);
        row(label);
        ImGui::PushID(known->name);
        // Small numbers change slowly and large ones quickly.
        const float step = std::max(speed, std::abs(particles.*value) * 0.01F);
        changed |= ImGui::DragFloat("##number", &(particles.*value), step, known->low, known->high,
                                    format, ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("%s", help);
        ImGui::PopID();
    };
    const auto part = [&](const char* label, float P::*value, const char* help) {
        ImGui::PushID(label);
        changed |= edit_fraction(label, "##part", particles.*value, help);
        ImGui::PopID();
    };
    const auto colour = [&](const char* label, Vec3& linear) {
        row(label);
        Vec3 shown = srgb_from_linear(linear);
        ImGui::PushID(label);
        if (ImGui::ColorEdit3("##colour", &shown.x,
                              ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB)) {
            linear = linear_from_srgb(shown);
            changed = true;
        }
        ImGui::PopID();
    };
    const auto flag = [&](const char* label, bool& value, const char* help) {
        row(label);
        ImGui::PushID(label);
        changed |= ImGui::Checkbox("##flag", &value);
        ImGui::SetItemTooltip("%s", help);
        ImGui::PopID();
    };
    if (ui::begin_card(icon::fire, "Particles", &removed)) {
        row("Look");
        constexpr std::array looks{"Glow", "Smoke", "Flame", "Spark", "Drop", "Picture"};
        int look = static_cast<int>(particles.look);
        if (ImGui::Combo("##look", &look, looks.data(), static_cast<int>(looks.size()))) {
            particles.look = static_cast<P::Look>(look);
            changed = true;
        }
        if (particles.look == P::Look::Picture) {
            if (draw_picture_choice(particles, files)) {
                particles.picture.reset();
                changed = true;
            }
            number("Columns", &P::columns, 0.05F, "%.0f",
                   "For a picture with several in it, shown one after the other");
            number("Rows", &P::rows, 0.05F, "%.0f", "The same from top to bottom");
            particles.columns = std::round(particles.columns);
            particles.rows = std::round(particles.rows);
        }
        flag("Enabled", particles.enabled, "Off hides it without losing its settings");
        number("Per second", &P::rate, 0.5F, "%.0f", "How many new ones appear in each second");
        number("At once", &P::burst, 0.5F, "%.0f", "How many appear together, as in an explosion");
        particles.burst = std::round(particles.burst);
        number("Life", &P::lifetime, 0.01F, "%.2f s", "How long each one lasts");
        part("Differ", &P::lifetime_spread, "How much their lives differ");
        flag("Repeat", particles.repeat, "Begins again after its duration");
        number("Duration", &P::duration, 0.01F, "%.2f s", "Until it ends or begins again");
        number("Delay", &P::delay, 0.01F, "%.2f s", "Before it begins");
        ui::end_card();
    }
    if (ui::begin_card(icon::move, "Particle motion")) {
        row("Area");
        changed |= ui::edit_vector("area", particles.area, 0.02F, "%.2f", 0.0F);
        number("Speed", &P::speed, 0.02F, "%.2f m/s", "Along the green Y axis of the object");
        part("Differ", &P::speed_spread, "How much their speeds differ");
        number("Cone", &P::angle, 0.5F, "%.0f\xC2\xB0", "0 is a beam, 180 is to all sides");
        number("Gravity", &P::gravity, 0.05F, "%.2f", "9.8 falls like a stone. Below 0 it rises");
        number("Drag", &P::drag, 0.01F, "%.2f", "How strongly the air slows them down");
        number("Turbulence", &P::turbulence, 0.01F, "%.2f m/s", "How much they wobble");
        number("Orbit", &P::orbit, 1.0F, "%.0f\xC2\xB0/s", "How fast they circle");
        flag("Ground", particles.ground, "They land at a height of 0");
        ui::end_card();
    }
    if (ui::begin_card(icon::image, "Particle look")) {
        number("First size", &P::size_start, 0.005F, "%.3f m", "When they appear");
        number("Last size", &P::size_end, 0.005F, "%.3f m", "When they vanish");
        part("Differ", &P::size_spread, "How much their sizes differ");
        number("Spin", &P::spin, 1.0F, "%.0f\xC2\xB0/s", "How fast they turn, at most");
        number("Stretch", &P::stretch, 0.002F, "%.3f s", "Makes fast ones long");
        colour("First", particles.colour_start);
        colour("Middle", particles.colour_middle);
        colour("Last", particles.colour_end);
        part("Opacity", &P::opacity, "How much of what is behind they hide");
        number("Glow", &P::glow, 0.02F, "%.2f", "How much light of their colour they give off");
        part("Add light", &P::additive, "0 covers like smoke, 1 only adds light like fire");
        ui::end_card();
    }
    if (removed) {
        components.particles.reset();
        changed = true;
    }
    if (changed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_water(Document& document, Entity entity) {
    using W = scene::WaterComponent;
    scene::Components components = document.scene().components(entity);
    if (!components.water) {
        return;
    }
    W& water = *components.water;
    bool removed = false;
    bool changed = false;
    const auto number = [&](const char* label, float W::*value, float speed, const char* format,
                            const char* help) {
        const auto known =
            std::ranges::find(scene::water_numbers(), value, &scene::WaterNumber::value);
        row(label);
        ImGui::PushID(known->name);
        const float step = std::max(speed, std::abs(water.*value) * 0.01F);
        changed |= ImGui::DragFloat("##number", &(water.*value), step, known->low, known->high,
                                    format, ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("%s", help);
        ImGui::PopID();
    };
    const auto flag = [&](const char* label, bool& value, const char* help) {
        row(label);
        ImGui::PushID(label);
        changed |= ImGui::Checkbox("##flag", &value);
        ImGui::SetItemTooltip("%s", help);
        ImGui::PopID();
    };
    if (ui::begin_card(icon::water, "Water", &removed)) {
        flag("Endless", water.endless, "Reaches the horizon on all sides, like the sea");
        number("Wave height", &W::wave_height, 0.01F, "%.2f m",
               "From the lowest to the highest place of the larger waves. 0 is flat");
        number("Wave length", &W::wave_length, 0.05F, "%.1f m",
               "From one large wave to the next. Short and high ones get foam");
        number("Direction", &W::wave_direction, 0.5F, "%.0f\xC2\xB0", "Where the waves go");
        number("Speed", &W::wave_speed, 0.01F, "%.2f", "1 is as fast as in nature, 0 stands still");
        row("Colour");
        Vec3 shown = srgb_from_linear(water.colour);
        if (ImGui::ColorEdit3("##water colour", &shown.x,
                              ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB)) {
            water.colour = linear_from_srgb(shown);
            changed = true;
        }
        ImGui::SetItemTooltip("Of deep water");
        number("Clarity", &W::clarity, 0.02F, "%.2f m",
               "How far one sees in it. After so many metres, a third of the light is left");
        changed |= edit_fraction("Foam", "##foam", water.foam,
                                 "On steep waves and where things touch the water");
        flag("Ripples", water.ripples, "While playing, things that move in the water make ripples");
        number("Density", &W::density, 1.0F, "%.0f kg/m\xC2\xB3",
               "What is lighter than that floats. 1000 is fresh water");
        ui::end_card();
    }
    if (removed) {
        components.water.reset();
        changed = true;
    }
    if (changed) {
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_bones(Document& document, Entity entity) {
    scene::Components components = document.scene().components(entity);
    if (components.bone && ui::begin_card(icon::bone, "Bone")) {
        row("Length");
        if (ImGui::DragFloat("##length", &components.bone->length, 0.005F, scene::min_bone_length,
                             scene::max_bone_length, "%.3f m", ImGuiSliderFlags_AlwaysClamp)) {
            report(document.set_components(edited_, components));
        }
        ui::end_card();
    }
    bool removed = false;
    if (components.skin && ui::begin_card(icon::link, "Bones", &removed)) {
        const std::size_t points = components.skin->weights ? components.skin->weights->size() : 0;
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextDisabled("%zu bones bend %zu points. The tab Rigging changes them.",
                            components.skin->bones.size(), points);
        ImGui::PopTextWrapPos();
        ui::end_card();
    }
    if (removed) {
        components.skin.reset();
        report(document.set_components(edited_, components));
    }
}

void InspectorPanel::draw_add_button(Document& document, Entity entity) {
    scene::Components components = document.scene().components(entity);
    if (components.shape && components.light && components.body && components.sky &&
        components.clouds && components.fog && components.particles && components.water) {
        return;
    }
    ImGui::Dummy({0.0F, ui::px(2.0F)});
    if (ui::text_button(icon::add, "Add", "Give this object something more", false, -0.001F)) {
        ImGui::OpenPopup("add");
    }
    if (ImGui::BeginPopup("add")) {
        bool changed = false;
        const auto item = [&changed](const char* symbol, const char* name, auto& component,
                                     auto value) {
            const std::string label = std::string(symbol) + "   " + name;
            if (!component && ImGui::MenuItem(label.c_str())) {
                component = value;
                changed = true;
            }
        };
        item(icon::shape, "Shape", components.shape, scene::ShapeComponent{});
        item(icon::sun, "Light", components.light, scene::LightComponent{});
        item(icon::physics, "Physics", components.body, scene::BodyComponent{});
        item(icon::sky, "Sky", components.sky, scene::SkyComponent{});
        item(icon::clouds, "Clouds", components.clouds, scene::CloudsComponent{});
        item(icon::fog, "Fog", components.fog, scene::FogComponent{});
        item(icon::fire, "Particles", components.particles, scene::ParticlesComponent{});
        item(icon::water, "Water", components.water, scene::WaterComponent{});
        if (changed) {
            report(document.set_components(edited_, components));
        }
        ImGui::EndPopup();
    }
}

} // namespace nf::editor
