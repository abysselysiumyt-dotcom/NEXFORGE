// SPDX-License-Identifier: Apache-2.0
#include "panels/materials_panel.hpp"

#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/geometry/mesh_tools.hpp"
#include "nexforge/material/material_file.hpp"
#include "nexforge/material/templates.hpp"
#include "nexforge/project/project.hpp"
#include "nexforge/scene/sky.hpp"
#include "panels/effects_panel.hpp"
#include "panels/panels.hpp"
#include "ui/icons.hpp"
#include "ui/widgets.hpp"

#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <system_error>

namespace nf::editor {
namespace {

using material::Graph;
using material::Node;
using material::NodeId;
using material::PictureUse;
using material::Pin;

constexpr std::array<const char*, 4> use_names{"Colour", "Numbers", "Normal map",
                                               "Normal map (DirectX)"};
constexpr std::array<const char*, 4> use_helps{
    "What one sees, such as base colour or glow", "Roughness, metallic, height and masks",
    "With Y up, as from Blender and most websites (\"GL\")",
    "With Y down, as from Unreal (\"DX\"). Choose this if dents look like bumps"};

constexpr std::array<const char*, 6> blend_names{"Opaque",   "Masked",   "Translucent",
                                                 "Additive", "Modulate", "Alpha composite"};
constexpr std::array<const char*, 6> blend_helps{
    "Solid. The usual one, and the fastest",
    "With holes, where the opacity mask is below its limit. For leaves, fences and nets",
    "See-through, as far as the opacity says. For glass, water and smoke",
    "Only adds light to what is behind it. For fire, holograms and light rays",
    "Multiplies what is behind it, like a coloured filter. Light does not matter to it",
    "See-through, for pictures whose colours were already multiplied with their alpha"};
constexpr std::array<const char*, 8> shading_names{
    "Default lit",       "Unlit", "Subsurface",      "Skin", "Clear coat",
    "Two sided foliage", "Cloth", "Thin translucent"};
constexpr std::array<const char*, 8> shading_helps{
    "Metal, plastic, wood, stone and most other things",
    "Only its emissive colour, whatever the light is. For screens and signs",
    "Light goes into it and comes out again. For wax, jade, ice and milk",
    "Like Subsurface, but red light goes farther, which makes skin look soft",
    "A thin layer of lacquer over something else. For cars, varnish and carbon fibre",
    "Light shines through from behind. For leaves, paper and lamp shades",
    "With soft fuzz around its rim. For velvet, wool and peaches",
    "Coloured glass: it tints what is behind it, and keeps its highlights. Needs a see-through "
    "blend mode"};
constexpr std::array<const char*, 4> refraction_names{"None", "Index of refraction",
                                                      "Pixel normal offset", "2D offset"};
constexpr std::array<const char*, 4> refraction_helps{
    "What is behind it stays where it is",
    "Bends it like a solid piece. 1 is air, 1.33 is water and 1.5 is glass",
    "Bends it only where the normal map does, so flat glass stays clear",
    "Moves it by a part of the picture, from left to right and from top to bottom"};
constexpr std::array<const char*, 3> wrap_names{"Clamp", "Wrap", "Mirror"}; // As in nf::Wrap.
constexpr std::array<const char*, 3> wrap_helps{"Goes on with the colour of its edge",
                                                "Begins again", "Begins again the other way round"};
constexpr std::array<const char*, 3> mip_names{"Automatic", "Level", "Bias"};
constexpr std::array<const char*, 3> mip_helps{
    "As sharp as it can be without flickering",
    "Always uses one of its smaller copies, 0 being the largest. Blurs it",
    "So many copies smaller than usual. Below 0 it is sharper, and may flicker"};

/// What is connected to the input "Tex".
const material::Link* graph_link_to_texture(const Graph& graph, const Node& node) {
    const auto pin = material::find_pin(node.type->inputs, "texture");
    return pin ? graph.link_to(node.id, *pin) : nullptr;
}

/// A list to choose from, with an explanation for each. Nothing if nothing else was chosen.
template <std::size_t Count>
std::optional<std::size_t> choose_from(const char* id, const std::array<const char*, Count>& names,
                                       const std::array<const char*, Count>& helps,
                                       std::size_t current) {
    std::optional<std::size_t> chosen;
    if (ImGui::BeginCombo(id, names.at(current), ImGuiComboFlags_HeightLargest)) {
        for (std::size_t i = 0; i < Count; ++i) {
            if (ImGui::Selectable(names.at(i), i == current) && i != current) {
                chosen = i;
            }
            ImGui::SetItemTooltip("%s", helps.at(i));
        }
        ImGui::EndCombo();
    } else {
        ImGui::SetItemTooltip("%s", helps.at(current));
    }
    return chosen;
}

scene::Scene ball_with(AssetId material) {
    scene::Scene scene;
    scene::Components components;
    components.shape = scene::ShapeComponent{scene::Shape::Sphere, {0.55F, 0.02F, 0.02F}};
    components.shape->material = material;
    (void)scene.set_components(scene.create("Ball"), components);
    return scene;
}

void draw_tile(EffectPreviews& previews, const std::string& key, std::uint64_t version, ImVec2 size,
               const std::string& name, const EffectPreviews::Make& make) {
    const ImVec2 low = ImGui::GetItemRectMin();
    const bool hovered = ImGui::IsItemHovered();
    const auto texture = previews.show(key, version, hovered, make);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 high{low.x + size.x, low.y + size.y};
    list.AddRectFilled(low, high, ui::packed(hovered ? ui::colour::hover : ui::colour::card),
                       ui::px(8.0F));
    const float edge = ui::px(4.0F);
    const float text = ImGui::GetTextLineHeight() + ui::px(8.0F);
    draw_picture(texture, {low.x + edge, low.y + edge}, {high.x - edge, high.y - text},
                 icon::material);
    const float space = size.x - edge * 2.0F;
    const float width = std::min(ImGui::CalcTextSize(name.c_str()).x, space);
    ui::fitted_text(list, {low.x + (size.x - width) * 0.5F, high.y - text + ui::px(4.0F)}, space,
                    ui::packed(ui::colour::text), name.c_str());
}

/// Left of the output, below what is there already.
Vec2 free_place(const Graph& graph) {
    Vec2 place{graph.output().place.x - node_width - 110.0F, graph.output().place.y - 60.0F};
    const auto taken = [&] {
        const NodeRect wanted{place, {place.x + node_width, place.y + 166.0F}};
        return std::ranges::any_of(graph.nodes(), [&](const Node& node) {
            return node.type != &material::comment_type() && wanted.touches(rect_of(graph, node));
        });
    };
    while (taken()) {
        place.y += 20.0F;
    }
    return place;
}

std::string key_of(const std::filesystem::path& file) { return "material:" + display_path(file); }

} // namespace

void draw_material_tile(EffectPreviews& previews, project::AssetLibrary& library,
                        const std::filesystem::path& file, std::uint64_t version, ImVec2 size) {
    const std::string name = display_path(file.stem());
    if (ImGui::BeginDragDropSource()) {
        const std::string path = display_path(file);
        ImGui::SetDragDropPayload(material_payload, path.data(), path.size());
        ImGui::Text("%s  %s", icon::material, name.c_str());
        ImGui::EndDragDropSource();
    } else {
        ImGui::SetItemTooltip("%s\nDrag it onto an object in the viewport", name.c_str());
    }
    draw_tile(previews, key_of(file), version, size, name, [&]() -> std::optional<scene::Scene> {
        const auto id = library.id_of(file);
        if (!id) {
            log::warning("studio", "{}", id.error().message);
            return std::nullopt;
        }
        previews.scenes().materials().refresh();
        return ball_with(id.value());
    });
}

MaterialsPanel::~MaterialsPanel() {
    if (target_ != ray::TextureHandle{}) {
        (void)renderer_.destroy_texture(target_);
    }
}

Status MaterialsPanel::open(AssetId id, const std::filesystem::path& file) {
    if (open_ && open_->id == id) {
        return {};
    }
    auto graph = material::load_material(file);
    if (!graph) {
        return graph.error();
    }
    if (open_) {
        closed_.insert_or_assign(open_->id, std::move(open_->editor));
        open_.reset();
    }
    MaterialEditor editor{graph.value()};
    if (const auto known = closed_.find(id); known != closed_.end()) {
        editor = std::move(known->second);
        closed_.erase(known);
        if (editor.graph() != graph.value()) {
            editor.replace(std::move(graph).value());
        }
    }
    std::error_code error;
    const std::uint64_t revision = editor.revision();
    open_.emplace(Open{id, file, std::filesystem::last_write_time(file, error), std::move(editor),
                       0, revision, 0.0F});
    graph_.show_all();
    naming_ = false;
    return {};
}

Status MaterialsPanel::close(MaterialCache& cache) {
    if (!open_) {
        return {};
    }
    const Status saved = pending() ? save(cache) : Status();
    if (saved) { // Otherwise the changes would be gone.
        closed_.insert_or_assign(open_->id, std::move(open_->editor));
        open_.reset();
    }
    return saved;
}

void MaterialsPanel::forget() {
    open_.reset();
    closed_.clear();
    ++generation_;
}

Status MaterialsPanel::save(MaterialCache& cache) {
    if (!open_) {
        return {};
    }
    const std::uint64_t revision = open_->editor.revision();
    open_->since_change = 0.0F;
    NF_RETURN_IF_ERROR(material::save_material(open_->editor.graph(), open_->file));
    open_->saved_revision = revision;
    std::error_code error;
    open_->time = std::filesystem::last_write_time(open_->file, error);
    cache.settle(open_->id);
    return {};
}

Status MaterialsPanel::update(MaterialCache& cache, float seconds) {
    if (!open_) {
        return {};
    }
    const bool busy = ImGui::IsAnyItemActive();
    if (!busy) {
        open_->editor.end_gesture();
    }
    if (open_->shown_revision != open_->editor.revision()) {
        open_->shown_revision = open_->editor.revision();
        open_->since_change = 0.0F;
        cache.edit(open_->id, open_->editor.graph());
    }
    if (pending() && !busy) {
        open_->since_change += seconds;
        constexpr float moment = 0.4F;
        if (open_->since_change > moment) {
            return save(cache);
        }
    }
    return {};
}

Status MaterialsPanel::follow_file(const project::AssetLibrary& library) {
    if (!open_ || pending()) {
        return {};
    }
    const auto file = library.find(open_->id);
    if (!file) {
        open_.reset(); // It was deleted.
        return {};
    }
    open_->file = *file;
    std::error_code error;
    const auto time = std::filesystem::last_write_time(*file, error);
    if (error || time == open_->time) {
        return {};
    }
    open_->time = time;
    auto graph = material::load_material(*file);
    if (!graph) {
        return graph.error();
    }
    open_->editor.replace(std::move(graph).value());
    open_->saved_revision = open_->editor.revision();
    return {};
}

void MaterialsPanel::keys() {
    if (!open_) {
        return;
    }
    MaterialEditor& editor = open_->editor;
    const auto pressed = [](ImGuiKeyChord chord, ImGuiInputFlags flags = 0) {
        return ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal | flags);
    };
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        editor.undo();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_Repeat) ||
        pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_Repeat)) {
        editor.redo();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_A)) {
        editor.select_all();
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
        editor.duplicate_selected();
    }
    const bool cut = pressed(ImGuiMod_Ctrl | ImGuiKey_X);
    if ((cut || pressed(ImGuiMod_Ctrl | ImGuiKey_C)) && editor.can_copy()) {
        copied_ = editor.copy();
        if (cut) {
            editor.delete_selected();
        }
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_V) && copied_) {
        // Beside where they came from, so that one sees them.
        Vec2 place;
        for (const Node& node : copied_->nodes()) {
            if (node.id != copied_->output().id) {
                place = {node.place.x + 40.0F, node.place.y + 40.0F};
                break;
            }
        }
        editor.paste(*copied_, place);
    }
    graph_.keys(editor);
}

void MaterialsPanel::give_picture(AssetId picture, const std::string& file_name) {
    if (!open_) {
        return;
    }
    open_->editor.change("Choose picture", [&](Graph& graph) {
        for (const NodeId id : open_->editor.selection()) {
            Node* node = graph.find(id);
            if (node != nullptr && material::has_picture(*node->type)) {
                node->picture = picture;
                if (const PictureUse guess = guess_use(file_name); guess != PictureUse::Colour) {
                    node->use = guess;
                }
            }
        }
    });
}

void MaterialsPanel::add_picture(AssetId picture, const std::string& file_name) {
    if (open_) {
        const Vec2 place = free_place(open_->editor.graph());
        (void)open_->editor.add_picture(picture, file_name, place);
        graph_.show_all();
    }
}

std::optional<MaterialsPanel::Request> MaterialsPanel::draw(const Context& context) {
    std::optional<Request> request;
    draw_preview();
    draw_details(context, request);
    draw_graph(context, request);
    draw_delete_dialog(request);
    return request;
}

void MaterialsPanel::draw_graph(const Context& context, std::optional<Request>& request) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    const bool shown =
        ImGui::Begin("Material graph", nullptr,
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!shown) {
        ImGui::End();
        return;
    }
    if (!open_ && context.library == nullptr) {
        ui::empty_note(icon::material, "Materials need a project. See File > Projects.");
        ImGui::End();
        return;
    }
    if (!open_) {
        ImGui::SetCursorPos(
            {ImGui::GetCursorPosX() + ui::px(10.0F), ImGui::GetCursorPosY() + ui::px(8.0F)});
        draw_gallery(context, request);
        ImGui::End();
        return;
    }
    MaterialEditor& editor = open_->editor;
    ImGui::SetCursorPos(
        {ImGui::GetCursorPosX() + ui::px(8.0F), ImGui::GetCursorPosY() + ui::px(6.0F)});
    bool leave = ui::text_button(icon::gallery, "All materials", "Saves this one, and shows all");
    ImGui::SameLine(0.0F, ui::px(10.0F));
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(ui::bold(), 0.0F);
    ImGui::TextUnformatted(display_path(open_->file.stem()).c_str());
    ImGui::PopFont();
    ImGui::SameLine(0.0F, ui::px(16.0F));
    if (ui::text_button(icon::add, "Add node", "Or right click in the graph")) {
        graph_.open_menu();
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::comment,
                         .id = "comment",
                         .help = "A frame with a title around the selected nodes. Key: C"})) {
        (void)editor.add_comment({});
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::arrange,
                         .id = "arrange",
                         .help = "Arranges all nodes from left to right"})) {
        editor.arrange();
        graph_.show_all();
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::frame_all,
                         .id = "show all",
                         .help = "Shows all nodes. Key: Home. F shows the selected ones"})) {
        graph_.show_all();
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::undo,
                         .id = "undo material",
                         .help = "Undo. Keys: Ctrl+Z",
                         .enabled = editor.can_undo()})) {
        editor.undo();
    }
    ImGui::SameLine();
    if (ui::icon_button({.icon = icon::redo,
                         .id = "redo material",
                         .help = "Redo. Keys: Ctrl+Y",
                         .enabled = editor.can_redo()})) {
        editor.redo();
    }
    ImGui::SameLine(0.0F, ui::px(12.0F));
    ImGui::BeginDisabled(!context.can_use);
    if (ui::text_button(icon::use_here, "Use on selected object",
                        context.can_use
                            ? "Gives this material to the object that is selected in the scene"
                            : "Select a shape or a model in the tab Scene first",
                        true)) {
        request = Request{Request::Kind::Use};
    }
    ImGui::EndDisabled();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui::px(2.0F));

    graph_.draw(editor, context.cache, context.cache.get(open_->id),
                display_path(open_->file.stem()));
    if (const auto drop = graph_.take_drop(); drop && context.library != nullptr) {
        if (const auto id = context.library->id_of(drop->file)) {
            (void)editor.add_picture(id.value(), display_path(drop->file.filename()), drop->place);
        } else {
            report(id.error());
        }
    }
    if (std::string message = graph_.take_message(); !message.empty()) {
        message_ = std::move(message);
        message_until_ = ImGui::GetTime() + 5.0;
    }
    std::string note = message_until_ > ImGui::GetTime() ? message_ : std::string();
    if (note.empty()) {
        note = context.cache.problem(open_->id);
    }
    if (!note.empty()) {
        const ImVec2 low = ImGui::GetWindowPos();
        const ImVec2 space = ImGui::CalcTextSize(note.c_str(), nullptr, false, ui::px(560.0F));
        const ImVec2 at{low.x + (ImGui::GetWindowWidth() - space.x) * 0.5F,
                        low.y + ImGui::GetWindowHeight() - space.y - ui::px(26.0F)};
        ImDrawList& list = *ImGui::GetWindowDrawList();
        list.AddRectFilled({at.x - ui::px(12.0F), at.y - ui::px(7.0F)},
                           {at.x + space.x + ui::px(12.0F), at.y + space.y + ui::px(7.0F)},
                           IM_COL32(110, 24, 20, 245), ui::px(6.0F));
        list.AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, ui::packed(ui::colour::text),
                     note.c_str(), nullptr, ui::px(560.0F));
    }
    ImGui::End();
    if (leave) {
        report(close(context.cache));
    }
}

void MaterialsPanel::draw_gallery(const Context& context, std::optional<Request>& request) {
    if (!ImGui::BeginChild("materials")) {
        ImGui::EndChild();
        return;
    }
    const ImVec2 size{ui::px(140.0F), ui::px(124.0F)};
    const float gap = ui::px(8.0F);
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const auto next = [&] {
        ImGui::SameLine(0.0F, gap);
        if (ImGui::GetCursorScreenPos().x + size.x > right) {
            ImGui::NewLine();
        }
    };
    const auto heading = [](const char* words) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::quiet);
        ImGui::TextUnformatted(words);
        ImGui::PopStyleColor();
    };
    const auto& own = context.library->materials();
    if (!own.empty()) {
        heading("My materials");
        bool first = true;
        for (const std::filesystem::path& file : own) {
            if (!std::exchange(first, false)) {
                next();
            }
            ImGui::PushID(display_path(file).c_str());
            if (ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav)) {
                request = Request{Request::Kind::Open, 0, file};
            }
            draw_material_tile(context.previews, *context.library, file, version_of(file), size);
            if (ImGui::BeginPopupContextItem("menu")) {
                if (ImGui::MenuItem("Open")) {
                    request = Request{Request::Kind::Open, 0, file};
                }
                if (ImGui::MenuItem("Delete...")) {
                    to_delete_ = file;
                    open_delete_ = true;
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::Spacing();
    }
    heading(own.empty() ? "Click one to make your first material" : "New, beginning with");
    static const std::vector<AssetId> ids = [] {
        std::vector<AssetId> made(material::templates().size());
        std::ranges::generate(made, AssetId::generate);
        return made;
    }();
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const material::Template& one = material::templates()[i];
        if (i > 0) {
            next();
        }
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("template", size, ImGuiButtonFlags_EnableNav)) {
            request = Request{Request::Kind::New, i};
        }
        ImGui::SetItemTooltip("%s", std::string(one.help).c_str());
        draw_tile(context.previews, "template:" + std::string(one.name), generation_, size,
                  std::string(one.name), [&]() -> std::optional<scene::Scene> {
                      context.previews.scenes().materials().edit(ids[i], one.make());
                      return ball_with(ids[i]);
                  });
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void MaterialsPanel::draw_input(const Node& node, std::size_t input) {
    MaterialEditor& editor = open_->editor;
    const Pin& pin = node.type->inputs[input];
    const bool end = node.type == &material::output_type();
    const std::string label(end ? material::output_pin(editor.graph().settings, pin.key).name
                                : pin.name);
    if (!matches(label)) {
        return;
    }
    ImGui::PushID(static_cast<int>(input));
    if (editor.graph().link_to(node.id, input) != nullptr) {
        ui::row(label.c_str(), ui::px(30.0F));
        ImGui::AlignTextToFramePadding();
        const bool used = material::input_used(editor.graph(), node, input);
        ImGui::TextDisabled("%s", used ? "Connected" : "Connected, but not used");
        ImGui::SameLine(ImGui::GetWindowWidth() - ui::px(46.0F));
        if (ui::icon_button({.icon = icon::close,
                             .id = "disconnect",
                             .help = "Takes the line away",
                             .size = 22.0F})) {
            editor.change("Disconnect", [&](Graph& graph) { graph.disconnect(node.id, input); });
        }
        ImGui::PopID();
        return;
    }
    if (pin.edit == Pin::Edit::None) {
        ui::row(label.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Not connected");
        ImGui::PopID();
        return;
    }
    Vec4 value = node.values[input];
    bool changed = false;
    const bool offset = pin.key == "refraction" &&
                        editor.graph().settings.refraction == material::Refraction::Offset;
    const auto drag = [&](float speed, float low, float high, const char* format) {
        changed |= ImGui::DragFloat("##value", &value.x, speed, low, high, format,
                                    low < high ? ImGuiSliderFlags_AlwaysClamp : 0);
    };
    ui::row(label.c_str());
    switch (offset ? Pin::Edit::Vector : pin.edit) {
    case Pin::Edit::Number:
        drag(0.01F, 0.0F, 0.0F, "%.3f");
        break;
    case Pin::Edit::Positive:
        drag(0.005F, 0.0F, 10000.0F, "%.3f");
        break;
    case Pin::Edit::Fraction:
        changed |= ImGui::SliderFloat("##value", &value.x, 0.0F, 1.0F, "%.2f",
                                      ImGuiSliderFlags_AlwaysClamp);
        break;
    case Pin::Edit::Count:
        drag(0.05F, 1.0F, 10.0F, "%.0f");
        value.x = std::round(value.x);
        break;
    case Pin::Edit::Angle:
        drag(0.5F, 0.0F, 0.0F, "%.1f\xC2\xB0");
        break;
    case Pin::Edit::Vector:
        changed |= ImGui::DragScalarN("##value", ImGuiDataType_Float, &value.x, pin.size, 0.01F,
                                      nullptr, nullptr, "%.2f");
        break;
    case Pin::Edit::Colour: {
        // More than white is a strength of its own, since a picker cannot show it.
        float strength = std::max({value.x, value.y, value.z, 1.0F});
        Vec3 shown = srgb_from_linear(Vec3{value.x, value.y, value.z} * (1.0F / strength));
        bool edited = ImGui::ColorEdit3(
            "##value", &shown.x, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB);
        ui::row("Strength");
        edited |= ImGui::DragFloat("##strength", &strength, 0.02F, 1.0F, 1000.0F, "%.2f",
                                   ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Above 1 it is brighter than white, for things that glow");
        if (edited) {
            const Vec3 linear = linear_from_srgb(shown) * strength;
            value = {linear.x, linear.y, linear.z, 0.0F};
            changed = true;
        }
        break;
    }
    case Pin::Edit::None:
        break;
    }
    if (changed) {
        if (pin.size <= 1 || (pin.edit == Pin::Edit::Number && !offset)) {
            value = {value.x, value.x, value.x, value.x};
        }
        editor.change(std::format("{} {}", label, node.id),
                      [&](Graph& graph) { graph.find(node.id)->values[input] = value; });
    }
    ImGui::PopID();
}

void MaterialsPanel::draw_picture(const Context& context, const Node& node,
                                  std::optional<Request>& request) {
    MaterialEditor& editor = open_->editor;
    const auto path = node.picture && context.library != nullptr
                          ? context.library->find(*node.picture)
                          : std::nullopt;
    ui::row("Picture");
    const std::string name = path           ? display_path(path->filename())
                             : node.picture ? "Missing"
                                            : "None";
    if (ImGui::BeginCombo("##picture", name.c_str()) && context.library != nullptr) {
        if (ImGui::Selectable("Import...")) {
            request = Request{Request::Kind::ImportPicture};
        }
        ImGui::Separator();
        for (const std::filesystem::path& file : context.library->pictures()) {
            if (ImGui::Selectable(display_path(file.filename()).c_str(), path == file)) {
                if (const auto id = context.library->id_of(file)) {
                    editor.select({node.id});
                    give_picture(id.value(), display_path(file.filename()));
                } else {
                    report(id.error());
                }
            }
        }
        ImGui::EndCombo();
    }
    ui::row("Meaning");
    if (const auto use =
            choose_from("##use", use_names, use_helps, static_cast<std::size_t>(node.use))) {
        editor.change("Picture meaning", [&](Graph& graph) {
            graph.find(node.id)->use = static_cast<PictureUse>(*use);
        });
    }
    ui::row("Edges");
    if (const auto wrap =
            choose_from("##wrap", wrap_names, wrap_helps, static_cast<std::size_t>(node.wrap))) {
        editor.change("Picture edges",
                      [&](Graph& graph) { graph.find(node.id)->wrap = static_cast<Wrap>(*wrap); });
    }
}

void MaterialsPanel::draw_node(const Context& context, const Node& shown,
                               std::optional<Request>& request) {
    const Node node = shown; // Changes may move the original.
    const material::NodeType& type = *node.type;
    const bool end = &type == &material::output_type();
    if (!ui::begin_card(end ? icon::material : icon::nodes, std::string(type.name).c_str())) {
        return;
    }
    if (!type.help.empty() && !end) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::quiet);
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextUnformatted(std::string(type.help).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    if (material::has_picture(type) &&
        graph_link_to_texture(open_->editor.graph(), node) == nullptr) {
        draw_picture(context, node, request);
    }
    if (&type == &material::comment_type()) {
        ui::row("Text");
        std::string text = node.text;
        if (ImGui::InputText("##text", &text)) {
            open_->editor.change("Comment",
                                 [&](Graph& graph) { graph.find(node.id)->text = text; });
        }
    }
    if (&type == &material::picture_type()) {
        ui::row("Mip mode");
        if (const auto mip =
                choose_from("##mip", mip_names, mip_helps, static_cast<std::size_t>(node.mip))) {
            open_->editor.change("Mip mode", [&](Graph& graph) {
                graph.find(node.id)->mip = static_cast<material::MipMode>(*mip);
            });
        }
    }
    for (std::size_t i = 0; i < type.inputs.size(); ++i) {
        // What does nothing would only be in the way here. The node still shows it.
        if (material::input_used(open_->editor.graph(), node, i) ||
            open_->editor.graph().link_to(node.id, i) != nullptr) {
            draw_input(node, i);
        }
    }
    ui::end_card();
}

bool MaterialsPanel::matches(std::string_view label) const {
    const auto same = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    return std::ranges::search(label, search_, same).begin() != label.end() || search_.empty();
}

void MaterialsPanel::draw_settings() {
    MaterialEditor& editor = open_->editor;
    material::Settings settings = editor.graph().settings;
    bool changed = false;
    const auto choice = [&](const char* label, const auto& names, const auto& helps, auto& value) {
        if (!matches(label)) {
            return;
        }
        ui::row(label);
        ImGui::PushID(label);
        if (const auto chosen =
                choose_from("##choice", names, helps, static_cast<std::size_t>(value))) {
            value = static_cast<std::remove_reference_t<decltype(value)>>(*chosen);
            changed = true;
        }
        ImGui::PopID();
    };
    const auto flag = [&](const char* label, bool& value, const char* help, bool inverted = false) {
        if (!matches(label)) {
            return;
        }
        ui::row(label);
        ImGui::PushID(label);
        bool shown = value != inverted;
        if (ImGui::Checkbox("##flag", &shown)) {
            value = shown != inverted;
            changed = true;
        }
        ImGui::PopID();
        ImGui::SetItemTooltip("%s", help);
    };
    const bool masked = settings.blend == material::Blend::Masked;
    if (ui::begin_card(icon::inspector, "Settings")) {
        choice("Blend mode", blend_names, blend_helps, settings.blend);
        choice("Shading model", shading_names, shading_helps, settings.shading);
        flag("Two sided", settings.double_sided,
             "Surfaces are also seen from behind. For leaves, cloth and paper");
        if (masked && matches("Mask clip value")) {
            ui::row("Mask clip value");
            changed |= ImGui::SliderFloat("##clip", &settings.mask_clip, 0.0F, 1.0F, "%.3f",
                                          ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("Where the opacity mask is below this, there is a hole");
        }
        if (masked) {
            flag("Dither mask", settings.dither_mask,
                 "Leaves out more or fewer single points, which looks half see-through");
        }
        flag("Cast shadow", settings.casts_shadow,
             settings.transparent() ? "See-through materials never throw a shadow"
                                    : "Throws a shadow on other things");
        flag("Fully rough", settings.fully_rough, "Ignores the roughness, and is faster");
        flag("World normals", settings.tangent_normals,
             "Off: normals are seen from the surface, as in normal maps. On: they are directions "
             "in the world",
             true);
        flag("Wireframe", settings.wireframe, "Only shows the edges of its triangles");
        ui::end_card();
    }
    if (settings.transparent() && ui::begin_card(icon::see_through, "Translucency")) {
        const material::Refraction before = settings.refraction;
        choice("Refraction", refraction_names, refraction_helps, settings.refraction);
        flag("Apply fog", settings.fog, "It gets fog, as everything else");
        flag("Always on top", settings.depth_test, "Is seen through everything in front of it",
             true);
        ui::end_card();
        if (settings.refraction != before) { // Begins with something that makes sense.
            const std::size_t pin =
                *material::find_pin(material::output_type().inputs, "refraction");
            const float start = settings.refraction == material::Refraction::Offset ? 0.0F : 1.3F;
            editor.change("Settings", [&](Graph& graph) {
                graph.find(graph.output().id)->values[pin] = {start, start, 0.0F, 0.0F};
            });
        }
    }
    if (changed) {
        editor.change("Settings", [&](Graph& graph) { graph.settings = settings; });
    }
}

void MaterialsPanel::draw_details(const Context& context, std::optional<Request>& request) {
    if (!ImGui::Begin("Material details")) {
        ImGui::End();
        return;
    }
    if (!open_) {
        ui::empty_note(icon::material, "Open a material to see its settings");
        ImGui::End();
        return;
    }
    MaterialEditor& editor = open_->editor;
    const ui::LabelWidth labels(138.0F); // "World position offset" is long.
    ui::search_field("##details", search_, "Search details", -0.001F);
    ImGui::PushID(static_cast<int>(editor.selection().empty() ? 0U : *editor.selection().begin()));
    const std::set<NodeId> selection = editor.selection();
    const bool whole = selection.empty() || selection.contains(editor.graph().output().id);
    if (whole && ui::begin_card(icon::file, "File")) {
        ui::row("Name");
        if (!naming_) {
            name_ = display_path(open_->file.stem());
        }
        const bool enter = ImGui::InputText("##name", &name_, ImGuiInputTextFlags_EnterReturnsTrue);
        naming_ = ImGui::IsItemActive();
        if ((enter || ImGui::IsItemDeactivatedAfterEdit()) &&
            name_ != display_path(open_->file.stem())) {
            request = Request{Request::Kind::Rename, 0, {}, name_};
        }
        ui::end_card();
    }
    if (whole) {
        draw_settings();
    }
    if (whole) {
        draw_node(context, editor.graph().output(), request);
    }
    int others = 0;
    for (const NodeId id : selection) {
        const Node* node = editor.graph().find(id);
        if (node == nullptr || id == editor.graph().output().id) {
            continue;
        }
        if (++others > 12) {
            ImGui::TextDisabled("And %zu more", selection.size() - 12);
            break;
        }
        ImGui::PushID(static_cast<int>(id));
        draw_node(context, *node, request);
        ImGui::PopID();
    }
    ImGui::PopID();
    ImGui::End();
}

void MaterialsPanel::draw_preview() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    preview_shown_ = ImGui::Begin(
        "Preview", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!preview_shown_ || !open_) {
        preview_shown_ = false;
        ImGui::End();
        return;
    }
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    wanted_size_ = {static_cast<std::uint32_t>(std::clamp(size.x, 16.0F, 2048.0F)),
                    static_cast<std::uint32_t>(std::clamp(size.y, 16.0F, 2048.0F))};
    if (target_ != ray::TextureHandle{}) {
        ImGui::GetWindowDrawList()->AddImage(ImTextureRef(ImGuiLayer::texture_id(target_)), low,
                                             {low.x + size.x, low.y + size.y});
    }
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("turn", {std::max(size.x, 1.0F), std::max(size.y, 1.0F)},
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive()) {
        camera_.orbit(-io.MouseDelta.x * 0.01F, io.MouseDelta.y * 0.01F);
    }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0F) {
        camera_.zoom(io.MouseWheel);
    }
    constexpr float button = 26.0F;
    ImGui::SetCursorScreenPos(
        {low.x + ui::px(8.0F), low.y + size.y - ui::px(button) - ui::px(12.0F)});
    ui::begin_group({ui::group_width(5, button), ui::px(button)});
    const std::array forms{std::tuple{Ball::Sphere, icon::sphere, "Ball"},
                           std::tuple{Ball::Cube, icon::cube, "Cube"},
                           std::tuple{Ball::Plane, icon::plane, "Plane"},
                           std::tuple{Ball::Cylinder, icon::cylinder, "Cylinder"},
                           std::tuple{Ball::Ring, icon::ring, "Ring"}};
    for (const auto& [form, symbol, help] : forms) {
        if (form != Ball::Sphere) {
            ImGui::SameLine(0.0F, ui::px(2.0F));
        }
        if (ui::icon_button({.icon = symbol,
                             .id = help,
                             .help = help,
                             .active = ball_ == form,
                             .size = button})) {
            ball_ = form;
        }
    }
    ImGui::End();
}

std::optional<ray::OffscreenView> MaterialsPanel::view(SceneRenderer& scenes, double seconds) {
    moves_ = false;
    if (!preview_shown_ || !open_) {
        return std::nullopt;
    }
    if (target_ == ray::TextureHandle{} || target_size_ != wanted_size_) {
        const auto made = renderer_.create_render_texture(wanted_size_, true);
        if (!made) {
            report(made.error());
            return std::nullopt;
        }
        if (target_ != ray::TextureHandle{}) {
            (void)renderer_.destroy_texture(target_);
        }
        target_ = made.value();
        target_size_ = wanted_size_;
    }
    if (actor_ == scene::Entity{}) {
        const scene::Entity sky = scene::add_sky(stage_);
        std::vector<scene::Entity> costly;
        for (const scene::Entity part : stage_.children(sky)) {
            const scene::Components& components = stage_.components(part);
            if (components.clouds || components.fog) {
                costly.push_back(part);
            }
        }
        for (const scene::Entity part : costly) {
            stage_.destroy(part);
        }
        actor_ = stage_.create("Preview");
    }
    static const scene::MeshRef cylinder(geometry::poly_cylinder());
    static const scene::MeshRef ring(geometry::poly_ring());
    scene::Components components;
    components.shape = scene::ShapeComponent{scene::Shape::Sphere, {0.55F, 0.02F, 0.02F}};
    components.shape->material = open_->id;
    switch (ball_) {
    case Ball::Sphere:
        break;
    case Ball::Cube:
        components.shape->shape = scene::Shape::Cube;
        break;
    case Ball::Plane:
        components.shape->shape = scene::Shape::Plane;
        break;
    case Ball::Cylinder:
        components.shape->shape = scene::Shape::Custom;
        components.shape->mesh = cylinder;
        components.shape->smooth = true;
        break;
    case Ball::Ring:
        components.shape->shape = scene::Shape::Custom;
        components.shape->mesh = ring;
        components.shape->smooth = true;
        components.shape->rounding = 1;
        break;
    }
    if (const Status set = stage_.set_components(actor_, components); !set) {
        report(set);
    }
    const SceneRenderer::Picture picture = scenes.collect(stage_, 0.0F, seconds);
    moves_ = picture.moves;
    ray::OffscreenView view;
    view.target = target_;
    view.view_projection = camera_.view_projection(static_cast<float>(target_size_.width) /
                                                   static_cast<float>(target_size_.height));
    view.draws = picture.draws;
    view.lighting = picture.lighting;
    view.time = picture.time;
    return view;
}

void MaterialsPanel::draw_delete_dialog(std::optional<Request>& request) {
    constexpr const char* title = "Delete material";
    if (std::exchange(open_delete_, false)) {
        ImGui::OpenPopup(title);
    }
    if (!ImGui::IsPopupOpen(title)) {
        return; // Or the next window would get the place below.
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5F, 0.5F});
    if (!ImGui::BeginPopupModal(
            title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    ImGui::Text("Delete \"%s\"? This cannot be undone.\nObjects that use it get their own colour "
                "again.",
                display_path(to_delete_.stem()).c_str());
    ImGui::Spacing();
    if (ImGui::Button("Delete")) {
        request = Request{Request::Kind::Delete, 0, to_delete_};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace nf::editor
