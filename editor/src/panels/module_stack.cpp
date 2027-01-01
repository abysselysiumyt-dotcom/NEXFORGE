// SPDX-License-Identifier: Apache-2.0
#include "panels/module_stack.hpp"

#include "nexforge/core/log.hpp"
#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <format>

namespace nf::editor {
namespace {

using scene::InputInfo;
using scene::ModuleGroup;
using scene::ModuleInfo;
using scene::ModuleType;
using scene::ModuleValue;
using scene::ParticleModule;
using scene::ParticlesComponent;
using ui::row;

constexpr const char* module_payload = "NEXFORGE_MODULE";

ImVec4 colour_of(ModuleGroup group) {
    switch (group) {
    case ModuleGroup::Emitter:
        return {0.94F, 0.58F, 0.20F, 1.0F};
    case ModuleGroup::Spawn:
        return {0.38F, 0.76F, 0.36F, 1.0F};
    case ModuleGroup::Update:
        return {0.24F, 0.68F, 0.78F, 1.0F};
    case ModuleGroup::Render:
        return {0.90F, 0.36F, 0.34F, 1.0F};
    }
    return ui::colour::quiet;
}

/// A short text that says what matters most about a module.
std::string facts_of(const ParticleModule& module) {
    const ModuleInfo& info = scene::info_of(module.type);
    if (module.type == ModuleType::SpawnFromOther) {
        return module.source.empty() ? "choose one" : module.source;
    }
    if (!info.choices.empty()) {
        return info.choices[module.choice];
    }
    const ModuleValue& value = module.inputs.front();
    using Mode = ModuleValue::Mode;
    if (value.mode == Mode::Curve) {
        return "curve";
    }
    if (value.mode == Mode::Formula) {
        return "formula";
    }
    if (info.inputs.front().kind != InputInfo::Kind::Number) {
        return {};
    }
    const auto short_text = [](float number) {
        return std::abs(number) >= 100.0F ? std::format("{:.0f}", number)
                                          : std::format("{:.3g}", number);
    };
    return value.mode == Mode::Random && value.value.x != value.other.x
               ? short_text(value.value.x) + " - " + short_text(value.other.x)
               : short_text(value.value.x);
}

bool edit_colour(const char* id, Vec3& linear) {
    // Very bright ones stay as bright as they are.
    const float most = std::max({linear.x, linear.y, linear.z, 1.0F});
    Vec3 shown = srgb_from_linear(linear * (1.0F / most));
    if (!ImGui::ColorEdit3(id, &shown.x,
                           ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB)) {
        return false;
    }
    linear = linear_from_srgb(shown) * most;
    return true;
}

bool edit_number(const char* id, float& number, const InputInfo& info) {
    // Small numbers change slowly and large ones quickly.
    const float step = std::max(0.002F, std::abs(number) * 0.01F);
    return ImGui::DragFloat(id, &number, step, info.low, info.high, info.format,
                            ImGuiSliderFlags_AlwaysClamp);
}

/// Edits one value in the width that is left.
bool edit_one(const char* id, Vec3& value, const InputInfo& info) {
    switch (info.kind) {
    case InputInfo::Kind::Number: {
        float number = value.x;
        if (!edit_number(id, number, info)) {
            return false;
        }
        value = {number, number, number};
        return true;
    }
    case InputInfo::Kind::Colour:
        return edit_colour(id, value);
    case InputInfo::Kind::Direction:
        break;
    }
    bool changed = false;
    const float gap = ui::px(3.0F);
    const float width = (ImGui::CalcItemWidth() - 2.0F * gap) / 3.0F;
    constexpr std::array colours{ui::colour::axis_x, ui::colour::axis_y, ui::colour::axis_z};
    ImGui::PushID(id);
    std::size_t i = 0;
    for (float* part : {&value.x, &value.y, &value.z}) {
        if (i > 0) {
            ImGui::SameLine(0.0F, gap);
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetNextItemWidth(width);
        InputInfo one = info;
        one.format = "%.2f";
        changed |= edit_number("##part", *part, one);
        const ImVec2 low = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddRectFilled(
            low, {low.x + ui::px(2.0F), ImGui::GetItemRectMax().y}, ui::packed(colours.at(i)));
        ImGui::PopID();
        ++i;
    }
    ImGui::PopID();
    return changed;
}

Vec3 clamped(Vec3 value, const InputInfo& info) {
    return {std::clamp(value.x, info.low, info.high), std::clamp(value.y, info.low, info.high),
            std::clamp(value.z, info.low, info.high)};
}

ImU32 screen_colour(Vec3 linear) {
    const float most = std::max({linear.x, linear.y, linear.z, 1.0F});
    const Vec3 shown = srgb_from_linear(linear * (1.0F / most));
    return ImGui::GetColorU32({shown.x, shown.y, shown.z, 1.0F});
}

} // namespace

void ModuleStack::choose(scene::EntityId emitter, std::size_t module) {
    if (chosen_ != Place{emitter, module}) {
        chosen_ = Place{emitter, module};
        typing_.reset();
        curve_ = {};
        curve_of_ = 0;
    }
}

bool ModuleStack::draw_add_menu(ParticlesComponent& particles, ModuleGroup group,
                                std::optional<std::size_t>& added) {
    if (!ImGui::BeginPopup("add module")) {
        return false;
    }
    if (ImGui::IsWindowAppearing()) {
        search_.clear();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(ui::px(230.0F));
    const bool enter = ImGui::InputTextWithHint("##search", "Search modules", &search_,
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::Separator();
    const auto lower = [](std::string text) {
        std::ranges::transform(text, text.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    const std::string wanted = lower(search_);
    bool changed = false;
    bool first = true;
    for (const ModuleInfo& info : scene::module_catalogue()) {
        if (info.group != group ||
            lower(std::string(info.label) + info.help).find(wanted) == std::string::npos) {
            continue;
        }
        const bool there = info.once && std::ranges::any_of(particles.modules, [&](const auto& m) {
                               return m.type == info.type;
                           });
        ImGui::BeginDisabled(there);
        const bool chosen = ImGui::MenuItem(info.label) || (enter && first && !there);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s%s", info.help, there ? "\nAn emitter can have only one" : "");
        first = first && there;
        if (chosen && !changed) {
            const ParticleModule& made = particles.add(scene::make_module(info.type));
            added = static_cast<std::size_t>(&made - particles.modules.data());
            changed = true;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
    return changed;
}

void ModuleStack::draw_rows(Document& document, scene::EntityId emitter) {
    const scene::Entity entity = document.scene().find(emitter);
    scene::Components components = document.scene().components(entity);
    ParticlesComponent& particles = *components.particles;
    bool changed = false;
    std::optional<std::size_t> now_chosen;
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetTextLineHeight() + ui::px(7.0F);
    const float edge = ui::px(8.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ui::px(4.0F), ui::px(1.0F)});
    struct Move {
        std::size_t from;
        std::size_t to;
    };
    std::optional<Move> move;
    std::optional<std::size_t> remove;
    std::optional<std::size_t> copy;
    for (std::size_t g = 0; g < scene::module_group_count; ++g) {
        const auto group = static_cast<ModuleGroup>(g);
        const ImVec4 colour = colour_of(group);
        ImGui::PushID(static_cast<int>(g));
        if (g > 0) {
            ImGui::Dummy({0.0F, ui::px(3.0F)});
        }
        ImVec2 low = ImGui::GetCursorScreenPos();
        ImDrawList& list = *ImGui::GetWindowDrawList();
        list.AddRectFilled(low, {low.x + width, low.y + height},
                           ui::packed(ui::faded(colour, 0.35F)), ui::px(4.0F));
        list.AddText({low.x + edge, low.y + ui::px(3.0F)}, ui::packed(ui::colour::text),
                     scene::name_of(group));
        ImGui::Dummy({width - height - ui::px(4.0F), height});
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        if (ui::icon_button({.icon = icon::add,
                             .id = "add",
                             .help = "Add a module to this group",
                             .size = (height / ui::px(1.0F))})) {
            ImGui::OpenPopup("add module");
        }
        ImGui::PopStyleColor();
        changed |= draw_add_menu(particles, group, now_chosen);

        for (std::size_t i = 0; i < particles.modules.size(); ++i) {
            ParticleModule& module = particles.modules[i];
            const ModuleInfo& info = scene::info_of(module.type);
            if (info.group != group) {
                continue;
            }
            ImGui::PushID(static_cast<int>(i));
            low = ImGui::GetCursorScreenPos();
            const ImVec2 high{low.x + width, low.y + height};
            ImGui::SetNextItemAllowOverlap();
            if (ImGui::InvisibleButton("module", {width, height}, ImGuiButtonFlags_EnableNav)) {
                now_chosen = i;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::SetItemTooltip("%s: %s", info.label, info.help);
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers)) {
                ImGui::SetDragDropPayload(module_payload, &i, sizeof(i));
                ImGui::TextUnformatted(info.label);
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(module_payload)) {
                    const std::size_t from = *static_cast<const std::size_t*>(payload->Data);
                    if (from < particles.modules.size() &&
                        scene::info_of(particles.modules[from].type).group == group) {
                        move = Move{from, i};
                    }
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::BeginPopupContextItem("module menu")) {
                now_chosen = i;
                if (ImGui::MenuItem("Duplicate", nullptr, false, !info.once)) {
                    copy = i;
                }
                if (ImGui::MenuItem("Usual values")) {
                    ParticleModule fresh = scene::make_module(module.type);
                    fresh.enabled = module.enabled;
                    module = std::move(fresh);
                    changed = true;
                }
                if (ImGui::MenuItem("Delete")) {
                    remove = i;
                }
                ImGui::EndPopup();
            }
            const bool chosen = chosen_ == Place{emitter, i} && document.is_selected(emitter);
            list.AddRectFilled(low, high,
                               ui::packed(chosen    ? ui::faded(ui::colour::accent, 0.55F)
                                          : hovered ? ui::colour::hover
                                                    : ui::colour::field),
                               ui::px(3.0F));
            list.AddRectFilled(low, {low.x + ui::px(3.0F), high.y}, ui::packed(colour));
            const std::string facts = facts_of(module);
            const float most = width * 0.45F;
            const float wide = std::min(ImGui::CalcTextSize(facts.c_str()).x, most);
            const float check = height;
            ui::fitted_text(list, {low.x + edge + check, low.y + ui::px(3.0F)},
                            width - edge * 2.0F - check - wide,
                            ui::packed(module.enabled ? ui::colour::text : ui::colour::quiet),
                            info.label);
            ui::fitted_text(list, {high.x - wide - ui::px(6.0F), low.y + ui::px(3.0F)}, wide,
                            ui::packed(ui::colour::quiet), facts.c_str());
            // A small box of its own, since the usual one is too large for these rows.
            const ImVec2 box{low.x + edge + ui::px(1.0F), low.y + (height - ui::px(12.0F)) * 0.5F};
            const ImVec2 box_end{box.x + ui::px(12.0F), box.y + ui::px(12.0F)};
            ImGui::SetCursorScreenPos({low.x + edge - ui::px(3.0F), low.y});
            if (ImGui::InvisibleButton("enabled", {check - ui::px(2.0F), height})) {
                module.enabled = !module.enabled;
                changed = true;
            }
            ImGui::SetItemTooltip(module.enabled ? "Switch it off" : "Switch it on");
            list.AddRectFilled(box, box_end,
                               ui::packed(module.enabled ? colour : ui::colour::button),
                               ui::px(3.0F));
            if (module.enabled) {
                const float s = ui::px(1.0F);
                list.AddLine({box.x + 3 * s, box.y + 6 * s}, {box.x + 5 * s, box.y + 9 * s},
                             ui::packed(ui::colour::gap), 1.6F * s);
                list.AddLine({box.x + 5 * s, box.y + 9 * s}, {box.x + 9.5F * s, box.y + 3 * s},
                             ui::packed(ui::colour::gap), 1.6F * s);
            }
            ImGui::SetCursorScreenPos(low);
            ImGui::Dummy({width, height});
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();

    auto& modules = particles.modules;
    if (move && move->from != move->to) {
        ParticleModule taken = std::move(modules[move->from]);
        modules.erase(modules.begin() + static_cast<std::ptrdiff_t>(move->from));
        modules.insert(modules.begin() + static_cast<std::ptrdiff_t>(move->to), std::move(taken));
        now_chosen = move->to;
        changed = true;
    } else if (copy) {
        modules.insert(modules.begin() + static_cast<std::ptrdiff_t>(*copy), modules[*copy]);
        now_chosen = *copy + 1;
        changed = true;
    } else if (remove) {
        modules.erase(modules.begin() + static_cast<std::ptrdiff_t>(*remove));
        now_chosen.reset();
        chosen_.reset();
        changed = true;
    }
    if (now_chosen) {
        choose(emitter, *now_chosen);
        if (!document.is_selected(emitter) || document.selected().size() > 1) {
            document.select(emitter);
        }
    }
    if (changed) {
        report(document.set_components(emitter, components));
    }
}

bool ModuleStack::draw_formula(ModuleValue& value, const InputInfo& info, std::size_t input) {
    const bool own = typing_ && typing_->place == *chosen_ && typing_->input == input;
    std::string text = own ? typing_->text : value.formula;
    bool changed = false;
    ImGui::SetNextItemWidth(-0.001F);
    if (ImGui::InputText("##formula", &text)) {
        typing_ = Typing{*chosen_, input, text, {}};
        if (const auto steps = scene::compile_formula(text, info.components())) {
            value.formula = text;
            changed = true;
        } else {
            typing_->problem = steps.error().message;
        }
    }
    if (!ImGui::IsItemActive()) { // Or it would cover what is wrong with it.
        ImGui::SetItemTooltip(
            "For example: sin(age * 6) * 0.5 + 0.5%s",
            info.components() == 3 ? "\nThree parts with commas: cos(age), 0, sin(age)" : "");
    }
    if (own && !typing_->problem.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::error);
        ImGui::TextWrapped("%s", typing_->problem.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ui::px(4.0F), ui::px(3.0F)});
    if (ImGui::TreeNode("What can I use?")) {
        for (const auto& names : {scene::formula_variables(), scene::formula_functions()}) {
            for (const scene::FormulaName& name : names) {
                ImGui::TextColored(ui::colour::symbol, "%s", name.name);
                ImGui::SameLine(ui::px(84.0F));
                ImGui::TextWrapped("%s", name.help);
            }
        }
        ImGui::TextWrapped("And + - * / %% ^ < > pi and brackets.");
        ImGui::TreePop();
    }
    ImGui::PopStyleVar();
    return changed;
}

bool ModuleStack::draw_curve(ModuleValue& value, const InputInfo& info) {
    bool changed = false;
    std::vector<scene::CurveKey>& keys = value.curve;
    curve_.key = std::min(curve_.key, keys.size() - 1);
    const bool one = info.components() == 1;
    const auto parts = [one](Vec3 v) {
        return one ? std::vector<float>{v.x} : std::vector<float>{v.x, v.y, v.z};
    };
    if (!curve_.dragging) {
        curve_.low = 0.0F;
        curve_.high = 0.0F;
        for (const scene::CurveKey& key : keys) {
            for (const float number : parts(key.value)) {
                curve_.low = std::min(curve_.low, number);
                curve_.high = std::max(curve_.high, number);
            }
        }
        if (curve_.high - curve_.low < 1e-4F) {
            curve_.high = curve_.low + 1.0F;
        }
        const float space = (curve_.high - curve_.low) * 0.15F;
        curve_.high = std::min(curve_.high + space, std::max(info.high, curve_.high));
        curve_.low = curve_.low < 0.0F ? curve_.low - space : curve_.low;
    }
    const ImVec2 size{ImGui::GetContentRegionAvail().x, ui::px(96.0F)};
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const float edge = ui::px(7.0F);
    const auto x_of = [&](float time) { return low.x + edge + time * (size.x - 2.0F * edge); };
    const auto y_of = [&](float number) {
        return low.y + edge +
               (curve_.high - number) / (curve_.high - curve_.low) * (size.y - 2.0F * edge);
    };
    ImGui::InvisibleButton("curve", size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    std::optional<std::size_t> under;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        for (const float number : parts(keys[i].value)) {
            if (std::hypot(x_of(keys[i].time) - mouse.x, y_of(number) - mouse.y) < ui::px(9.0F)) {
                under = i;
            }
        }
    }
    const float mouse_time =
        std::clamp((mouse.x - low.x - edge) / (size.x - 2.0F * edge), 0.0F, 1.0F);
    const float mouse_value =
        std::clamp(curve_.high - (mouse.y - low.y - edge) / (size.y - 2.0F * edge) *
                                     (curve_.high - curve_.low),
                   info.low, info.high);
    if (ImGui::IsItemActivated() && under) {
        curve_.key = *under;
        curve_.dragging = true;
    }
    if (hovered && !under && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        keys.size() < scene::max_curve_keys) {
        const Vec3 there = one ? Vec3{mouse_value, mouse_value, mouse_value} : value.at(mouse_time);
        const auto place = std::ranges::find_if(
            keys, [&](const scene::CurveKey& key) { return key.time > mouse_time; });
        curve_.key = static_cast<std::size_t>(place - keys.begin());
        keys.insert(place, {mouse_time, there});
        changed = true;
    } else if (hovered && under && keys.size() > 1 &&
               ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(*under));
        curve_.key = std::min(curve_.key, keys.size() - 1);
        changed = true;
    }
    if (curve_.dragging && ImGui::IsItemActive() &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0F)) {
        scene::CurveKey& key = keys[curve_.key];
        key.time = std::clamp(mouse_time, curve_.key > 0 ? keys[curve_.key - 1].time : 0.0F,
                              curve_.key + 1 < keys.size() ? keys[curve_.key + 1].time : 1.0F);
        if (one) {
            key.value = {mouse_value, mouse_value, mouse_value};
        }
        changed = true;
    }
    if (!ImGui::IsItemActive()) {
        curve_.dragging = false;
    }
    ImGui::SetItemTooltip("Drag a point. Double click adds one, right click takes one away");

    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 high{low.x + size.x, low.y + size.y};
    list.AddRectFilled(low, high, ui::packed(ui::colour::field), ui::px(4.0F));
    for (int i = 1; i < 4; ++i) {
        const float x = x_of(static_cast<float>(i) * 0.25F);
        list.AddLine({x, low.y}, {x, high.y}, ui::packed(ui::colour::card));
    }
    if (curve_.low <= 0.0F && curve_.high > 0.0F) {
        list.AddLine({low.x, y_of(0.0F)}, {high.x, y_of(0.0F)}, ui::packed(ui::colour::hover));
    }
    list.PushClipRect(low, high, true);
    constexpr std::array colours{ui::colour::axis_x, ui::colour::axis_y, ui::colour::axis_z};
    const std::size_t lines = one ? 1 : 3;
    for (std::size_t k = 0; k < lines; ++k) {
        const ImU32 colour = ui::packed(one ? ui::colour::key : colours.at(k));
        constexpr int samples = 64;
        for (int i = 0; i <= samples; ++i) {
            const float time = static_cast<float>(i) / float{samples};
            list.PathLineTo({x_of(time), y_of(parts(value.at(time))[k])});
        }
        list.PathStroke(colour, ui::px(1.8F));
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const ImVec2 at{x_of(keys[i].time), y_of(parts(keys[i].value)[k])};
            list.AddCircleFilled(at, ui::px(i == curve_.key ? 5.0F : 3.8F),
                                 i == curve_.key ? ui::packed(ui::colour::text) : colour);
        }
    }
    list.PopClipRect();
    const std::string top = std::format("{:.3g}", curve_.high);
    list.AddText({low.x + ui::px(4.0F), low.y + ui::px(1.0F)}, ui::packed(ui::colour::quiet),
                 top.c_str());
    return changed;
}

bool ModuleStack::draw_gradient(ModuleValue& value) {
    bool changed = false;
    std::vector<scene::CurveKey>& keys = value.curve;
    curve_.key = std::min(curve_.key, keys.size() - 1);
    const ImVec2 size{ImGui::GetContentRegionAvail().x, ui::px(38.0F)};
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const float edge = ui::px(7.0F);
    const float bar = ui::px(24.0F);
    const auto x_of = [&](float time) { return low.x + edge + time * (size.x - 2.0F * edge); };
    ImGui::InvisibleButton("gradient", size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float mouse_time =
        std::clamp((mouse.x - low.x - edge) / (size.x - 2.0F * edge), 0.0F, 1.0F);
    std::optional<std::size_t> under;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (std::abs(x_of(keys[i].time) - mouse.x) < ui::px(7.0F)) {
            under = i;
        }
    }
    if (ImGui::IsItemActivated() && under) {
        curve_.key = *under;
        curve_.dragging = true;
    }
    if (hovered && !under && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        keys.size() < scene::max_curve_keys) {
        const Vec3 there = value.at(mouse_time);
        const auto place = std::ranges::find_if(
            keys, [&](const scene::CurveKey& key) { return key.time > mouse_time; });
        curve_.key = static_cast<std::size_t>(place - keys.begin());
        keys.insert(place, {mouse_time, there});
        changed = true;
    } else if (hovered && under && keys.size() > 1 &&
               ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(*under));
        curve_.key = std::min(curve_.key, keys.size() - 1);
        changed = true;
    }
    if (curve_.dragging && ImGui::IsItemActive() &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0F)) {
        keys[curve_.key].time =
            std::clamp(mouse_time, curve_.key > 0 ? keys[curve_.key - 1].time : 0.0F,
                       curve_.key + 1 < keys.size() ? keys[curve_.key + 1].time : 1.0F);
        changed = true;
    }
    if (!ImGui::IsItemActive()) {
        curve_.dragging = false;
    }
    ImGui::SetItemTooltip(
        "From new to gone. Double click adds a colour, right click takes one away");
    ImDrawList& list = *ImGui::GetWindowDrawList();
    constexpr int pieces = 48;
    for (int i = 0; i < pieces; ++i) {
        const float a = static_cast<float>(i) / float{pieces};
        const float b = static_cast<float>(i + 1) / float{pieces};
        const ImU32 first = screen_colour(value.at(a));
        const ImU32 second = screen_colour(value.at(b));
        list.AddRectFilledMultiColor({x_of(a), low.y}, {x_of(b), low.y + bar}, first, second,
                                     second, first);
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const float x = x_of(keys[i].time);
        const float s = ui::px(6.0F);
        list.AddTriangleFilled({x, low.y + bar - s * 0.5F}, {x + s, low.y + bar + s * 1.6F},
                               {x - s, low.y + bar + s * 1.6F},
                               ui::packed(i == curve_.key ? ui::colour::text : ui::colour::quiet));
    }
    return changed;
}

bool ModuleStack::draw_value(ModuleValue& value, const InputInfo& info, std::size_t input) {
    using Mode = ModuleValue::Mode;
    bool changed = false;
    const float button = info.fixed ? 0.0F : ImGui::GetFrameHeight() + ui::px(3.0F);
    row(info.label, button);
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (value.mode == Mode::Constant) {
        changed = edit_one("##value", value.value, info);
        value.other = changed ? value.value : value.other;
    } else if (value.mode == Mode::Random && info.kind == InputInfo::Kind::Number) {
        const float gap = ui::px(3.0F);
        const float width = (ImGui::CalcItemWidth() - gap) * 0.5F;
        ImGui::SetNextItemWidth(width);
        changed |= edit_one("##low", value.value, info);
        ImGui::SetItemTooltip("From. Each particle gets its own value");
        ImGui::SameLine(0.0F, gap);
        ImGui::SetNextItemWidth(width);
        changed |= edit_one("##high", value.other, info);
        ImGui::SetItemTooltip("To. Each particle gets its own value");
    } else if (value.mode == Mode::Random) {
        changed |= edit_one("##low", value.value, info);
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled(value.mode == Mode::Curve ? "over its life" : "calculated");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && value.mode == Mode::Constant) {
        ImGui::SetTooltip("%s", info.help);
    }
    if (!info.fixed) {
        constexpr std::array names{"Value", "Random", "Curve", "Formula"};
        constexpr std::array symbols{"=", "?", "~", "fx"};
        constexpr std::array help{
            "The same for each particle", "Between two values, different for each particle",
            "Changes while the particle lives", "Calculated from its age, place, speed and more"};
        ImGui::SameLine(0.0F, 0.0F);
        ImGui::SetCursorScreenPos({right - ImGui::GetFrameHeight(), ImGui::GetCursorScreenPos().y});
        const auto mode = static_cast<std::size_t>(value.mode);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0F, ImGui::GetStyle().FramePadding.y});
        ImGui::PushStyleColor(ImGuiCol_Text, value.mode == Mode::Constant ? ui::colour::quiet
                                                                          : ui::colour::symbol);
        if (ImGui::Button(symbols.at(mode), {ImGui::GetFrameHeight(), 0.0F})) {
            ImGui::OpenPopup("mode");
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::SetItemTooltip("%s. Click for another way to set it", names.at(mode));
        if (ImGui::BeginPopup("mode")) {
            for (std::size_t i = 0; i < names.size(); ++i) {
                if (ImGui::MenuItem(names.at(i), symbols.at(i), i == mode) && i != mode) {
                    value.mode = static_cast<Mode>(i);
                    // What is there now stays as far as possible.
                    if (value.mode == Mode::Curve && value.curve.empty()) {
                        value.curve = {{0.0F, value.value}, {1.0F, clamped(value.other, info)}};
                    }
                    if (value.mode == Mode::Formula && value.formula.empty()) {
                        value.formula = info.components() == 1
                                            ? std::format("{}", value.value.x)
                                            : std::format("{}, {}, {}", value.value.x,
                                                          value.value.y, value.value.z);
                    }
                    typing_.reset();
                    curve_ = {};
                    curve_of_ = input;
                    changed = true;
                }
                ImGui::SetItemTooltip("%s", help.at(i));
            }
            ImGui::EndPopup();
        }
    }
    if (value.mode == Mode::Random && info.kind != InputInfo::Kind::Number) {
        row("to", button);
        changed |= edit_one("##high", value.other, info);
    }
    if (value.mode == Mode::Formula) {
        changed |= draw_formula(value, info, input);
    }
    if (value.mode == Mode::Curve) {
        const Curve other = curve_;
        if (curve_of_ != input) {
            curve_ = {};
        }
        const bool colour = info.kind == InputInfo::Kind::Colour;
        const bool touched = colour ? draw_gradient(value) : draw_curve(value, info);
        changed |= touched;
        const Curve own = curve_;
        if (curve_of_ != input && (touched || own.dragging)) {
            curve_of_ = input; // From now on, this is the one.
        } else if (curve_of_ != input) {
            curve_ = other;
        }
        scene::CurveKey& key = value.curve[std::min(own.key, value.curve.size() - 1)];
        row("Point");
        changed |= edit_one("##key", key.value, info);
        row("At");
        float percent = key.time * 100.0F;
        const auto index = static_cast<std::size_t>(&key - value.curve.data());
        if (ImGui::DragFloat("##time", &percent, 0.2F, 0.0F, 100.0F, "%.0f %% of its life",
                             ImGuiSliderFlags_AlwaysClamp)) {
            key.time =
                std::clamp(percent / 100.0F, index > 0 ? value.curve[index - 1].time : 0.0F,
                           index + 1 < value.curve.size() ? value.curve[index + 1].time : 1.0F);
            changed = true;
        }
        row("Smooth");
        changed |= ImGui::Checkbox("##smooth", &value.smooth);
    }
    return changed;
}

void ModuleStack::draw_details(Document& document, scene::EntityId emitter,
                               const std::function<bool(const ParticleModule&)>& draw_picture) {
    const scene::Entity entity = document.scene().find(emitter);
    scene::Components components = document.scene().components(entity);
    if (!components.particles || !chosen_ || chosen_->emitter != emitter ||
        chosen_->module >= components.particles->modules.size()) {
        return;
    }
    ParticleModule& module = components.particles->modules[chosen_->module];
    const ModuleInfo& info = scene::info_of(module.type);
    bool removed = false;
    bool changed = false;
    if (ui::begin_card(icon::quality, info.label, &removed)) {
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextDisabled("%s", info.help);
        ImGui::PopTextWrapPos();
        ImGui::BeginDisabled(!module.enabled);
        if (!info.choices.empty()) {
            row(module.type == ModuleType::Sprite ? "Look" : "Kind");
            if (ImGui::BeginCombo("##choice", info.choices[module.choice])) {
                for (std::size_t i = 0; i < info.choices.size(); ++i) {
                    if (ImGui::Selectable(info.choices[i], i == module.choice)) {
                        module.choice = static_cast<std::uint8_t>(i);
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
        }
        if (module.type == ModuleType::SpawnFromOther) {
            row("Emitter");
            if (ImGui::BeginCombo("##source",
                                  module.source.empty() ? "Choose" : module.source.c_str())) {
                for (const scene::Entity other :
                     document.scene().children(document.scene().parent(entity))) {
                    const auto& particles = document.scene().components(other).particles;
                    if (other == entity || !particles ||
                        particles->find(ModuleType::SpawnFromOther) != nullptr) {
                        continue;
                    }
                    const std::string& name = document.scene().name(other);
                    if (ImGui::Selectable(name.c_str(), name == module.source)) {
                        module.source = name;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("Another emitter of the same effect. It is found by its name");
        }
        if (module.type == ModuleType::Sprite && module.choice == scene::picture_look &&
            draw_picture(module)) {
            module.picture.reset();
            changed = true;
        }
        for (std::size_t i = 0; i < info.inputs.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            changed |= draw_value(module.inputs[i], info.inputs[i], i);
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        ui::end_card();
    }
    if (removed) {
        components.particles->modules.erase(components.particles->modules.begin() +
                                            static_cast<std::ptrdiff_t>(chosen_->module));
        chosen_.reset();
        changed = true;
    }
    if (changed) {
        // Whole numbers stay whole.
        for (ParticleModule& each : components.particles->modules) {
            const auto round = [&each](std::size_t i) {
                each.inputs[i].value.x = std::round(each.inputs[i].value.x);
            };
            if (each.type == ModuleType::SpawnBurst || (each.type == ModuleType::SpawnFromOther)) {
                round(0);
            } else if (each.type == ModuleType::Sprite) {
                round(3);
                round(4);
            }
        }
        report(document.set_components(emitter, components));
    }
}

std::uint64_t version_of(const ParticlesComponent& particles) {
    std::uint64_t hash = 1;
    const auto mix = [&hash](std::uint64_t value) {
        hash = (hash ^ value) * 0x100000001B3ULL;
        hash ^= hash >> 29U;
    };
    const auto vector = [&mix](Vec3 value) {
        for (const float number : {value.x, value.y, value.z}) {
            mix(std::bit_cast<std::uint32_t>(number));
        }
    };
    for (const ParticleModule& module : particles.modules) {
        mix((static_cast<std::uint64_t>(module.type) << 16U) + (module.enabled ? 256U : 0U) +
            module.choice);
        mix(std::hash<std::string>{}(module.source));
        if (module.picture) {
            mix(module.picture->low);
            mix(module.picture->high);
        }
        for (const ModuleValue& value : module.inputs) {
            mix(static_cast<std::uint64_t>(value.mode) * 2 + (value.smooth ? 1U : 0U));
            vector(value.value);
            vector(value.other);
            mix(std::hash<std::string>{}(value.formula));
            for (const scene::CurveKey& key : value.curve) {
                mix(std::bit_cast<std::uint32_t>(key.time));
                vector(key.value);
            }
        }
    }
    return hash;
}

} // namespace nf::editor
