// SPDX-License-Identifier: Apache-2.0
#include "panels/timeline_panel.hpp"

#include "panels/panels.hpp"
#include "ui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace nf::editor {
namespace {

using scene::Channel;
using scene::Easing;
using scene::Entity;
using scene::EntityId;
using ui::px;

constexpr std::array channel_names{"Position", "Rotation", "Scale"}; // As scene::Channel.
constexpr float row_height = 26.0F;
/// Keys land on multiples of this, unless Ctrl is held.
constexpr float grid = 0.05F;

/// Goes on in the same line, or begins a new one if there is not enough room.
void same_line_if_fits(float gap, float width) {
    ImGui::SameLine(0.0F, gap);
    if (ImGui::GetContentRegionAvail().x < width) {
        ImGui::NewLine();
    }
}

float snapped(float time) { return ImGui::GetIO().KeyCtrl ? time : std::round(time / grid) * grid; }

/// The distance between two labels, so that they do not touch.
float label_step(float pixels_per_second) {
    for (const float step : {0.1F, 0.25F, 0.5F, 1.0F, 2.0F, 5.0F, 10.0F, 30.0F, 60.0F, 300.0F}) {
        if (step * pixels_per_second >= px(52.0F)) {
            return step;
        }
    }
    return 600.0F;
}

void draw_diamond(ImDrawList& list, ImVec2 centre, float size, ImU32 fill, ImU32 line) {
    const ImVec2 up{centre.x, centre.y - size};
    const ImVec2 right{centre.x + size, centre.y};
    const ImVec2 down{centre.x, centre.y + size};
    const ImVec2 left{centre.x - size, centre.y};
    list.AddQuadFilled(up, right, down, left, fill);
    list.AddQuad(up, right, down, left, line, px(1.2F));
}

} // namespace

void TimelinePanel::toggle_preview(const Document& document) {
    previewing_ = !previewing_;
    const scene::Timeline& timeline = document.scene().timeline();
    // At the end, begin again.
    preview_time_ = document.time() >= timeline.length - scene::same_time
                        ? 0.0
                        : static_cast<double>(document.time());
}

void TimelinePanel::advance(Document& document, float seconds) {
    if (!previewing_) {
        return;
    }
    preview_time_ += static_cast<double>(seconds);
    const scene::Timeline& timeline = document.scene().timeline();
    document.set_time(timeline.at(preview_time_));
    if (!timeline.loop && preview_time_ >= static_cast<double>(timeline.length)) {
        previewing_ = false;
    }
}

void TimelinePanel::apply(Document& document, KeyEdit edit, const std::string& label) {
    const Status status = document.set_animations(edit.changes, label);
    report(status);
    if (status) {
        selected_ = std::move(edit.keys);
    }
}

void TimelinePanel::delete_selected_keys(Document& document) {
    apply(document, remove_keys(document.scene(), selected_), "Delete keys");
}

bool TimelinePanel::is_selected(const KeyRef& key) const {
    return std::ranges::any_of(selected_, [&](const KeyRef& other) {
        return other.entity == key.entity && other.channel == key.channel &&
               std::abs(other.time - key.time) < scene::same_time;
    });
}

void TimelinePanel::forget_missing_keys(const Document& document) {
    std::erase_if(selected_, [&](const KeyRef& key) {
        const Entity entity = document.scene().find(key.entity);
        if (entity == Entity{}) {
            return true;
        }
        const auto& animation = document.scene().components(entity).animation;
        return !animation || !animation->easing(key.channel, key.time);
    });
}

std::vector<TimelinePanel::Row> TimelinePanel::make_rows(const Document& document) const {
    std::vector<Row> rows;
    document.scene().visit([&](Entity entity, const Mat4&) {
        const EntityId id = document.scene().id(entity);
        const auto& animation = document.scene().components(entity).animation;
        if (!animation && !document.is_selected(id)) {
            return;
        }
        rows.push_back({id, std::nullopt, document.scene().name(entity)});
        if (animation && unfolded_.contains(id)) {
            for (const Channel channel : scene::all_channels) {
                if (animation->animates(channel)) {
                    rows.push_back(
                        {id, channel, channel_names.at(static_cast<std::size_t>(channel))});
                }
            }
        }
    });
    return rows;
}

std::vector<KeyRef> TimelinePanel::keys_of(const Document& document, const Row& row) const {
    std::vector<KeyRef> keys;
    const auto& animation =
        document.scene().components(document.scene().find(row.entity)).animation;
    if (animation) {
        for (const Channel channel : scene::all_channels) {
            if (!row.channel || *row.channel == channel) {
                for (const float time : animation->times(channel)) {
                    keys.push_back({row.entity, channel, time});
                }
            }
        }
    }
    return keys;
}

void TimelinePanel::draw(Document& document, std::optional<double> game_time) {
    const bool shown = ImGui::Begin("Timeline");
    focused_ = shown && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!shown) {
        ImGui::End();
        return;
    }
    const bool locked = game_time.has_value();
    if (locked) {
        previewing_ = false;
        drag_.reset();
    }
    forget_missing_keys(document);
    const scene::Timeline timeline = document.scene().timeline();
    const float time = locked ? timeline.at(*game_time) : document.time();
    ImGui::BeginDisabled(locked);
    draw_toolbar(document, time, locked);
    ImGui::EndDisabled();
    ImGui::Dummy({0.0F, 0.0F});

    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float names = std::min(px(190.0F), space.x * 0.3F);
    const float ruler = px(24.0F);
    if (space.y > ruler * 2.0F && space.x > px(200.0F)) {
        const float width = space.x - names - px(20.0F); // The last key needs some room.
        const float fit = width / timeline.length;
        const float pps = pixels_per_second_ > 0.0F ? std::max(pixels_per_second_, fit) : fit;
        view_start_ = std::clamp(view_start_, 0.0F, std::max(timeline.length - width / pps, 0.0F));
        const Scale scale{corner.x + names + px(8.0F), view_start_, pps};

        // Both the ruler and the tracks can be zoomed and pushed around.
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
            io.MousePos.x > corner.x + names) {
            if (io.MouseWheel != 0.0F && (io.KeyCtrl || io.MousePos.y < corner.y + ruler)) {
                zoom(std::pow(1.2F, io.MouseWheel), scale.time(io.MousePos.x), width,
                     timeline.length);
            } else if (io.MouseWheel != 0.0F && io.KeyShift) {
                view_start_ -= io.MouseWheel * px(60.0F) / pps;
            }
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0F)) {
                view_start_ -= io.MouseDelta.x / pps;
            }
        }

        draw_ruler(document, scale, {corner.x + names, corner.y},
                   {corner.x + space.x, corner.y + ruler}, locked);
        ImGui::SetCursorScreenPos({corner.x, corner.y + ruler});
        draw_rows(document, scale, names, locked);

        // Over everything: the playhead.
        const float x = scale.x(time);
        if (x >= corner.x + names - 1.0F && x <= corner.x + space.x) {
            ImDrawList& list = *ImGui::GetForegroundDrawList(ImGui::GetWindowViewport());
            const ImU32 colour = ui::packed(locked ? ui::colour::play : ui::colour::accent);
            if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
                list.AddLine({x, corner.y + ruler * 0.5F}, {x, corner.y + space.y}, colour,
                             px(1.5F));
                const float h = px(6.0F);
                list.AddRectFilled({x - h, corner.y + px(2.0F)}, {x + h, corner.y + px(12.0F)},
                                   colour, px(2.0F));
                list.AddTriangleFilled({x - h, corner.y + px(11.0F)}, {x + h, corner.y + px(11.0F)},
                                       {x, corner.y + px(18.0F)}, colour);
            }
        }
    }
    ImGui::End();
}

void TimelinePanel::zoom(float factor, float around, float width, float length) {
    const float fit = width / length;
    const float before = pixels_per_second_ > 0.0F ? std::max(pixels_per_second_, fit) : fit;
    const float after = std::clamp(before * factor, fit, px(1500.0F));
    pixels_per_second_ = after <= fit * 1.001F ? 0.0F : after;
    view_start_ = around - (around - view_start_) * before / after;
}

void TimelinePanel::draw_toolbar(Document& document, float time, bool locked) {
    const scene::Timeline timeline = document.scene().timeline();
    const auto tool = [](const char* symbol, const char* id, const char* help, bool active = false,
                         bool enabled = true) {
        const bool pressed = ui::icon_button(
            {.icon = symbol, .id = id, .help = help, .active = active, .enabled = enabled});
        ImGui::SameLine(0.0F, px(2.0F));
        return pressed;
    };
    const auto go_to = [&](float to) {
        previewing_ = false;
        document.set_time(to);
    };
    std::vector<EntityId> all;
    document.scene().visit(
        [&](Entity entity, const Mat4&) { all.push_back(document.scene().id(entity)); });
    // The keys of what is selected, or of everything.
    const std::vector<EntityId>& near = document.selected().empty() ? all : document.selected();

    if (tool(icon::to_start, "start", "Go to the start")) {
        go_to(0.0F);
    }
    if (tool(icon::previous, "previous", "Previous key")) {
        go_to(neighbour_key(document.scene(), near, document.time(), false).value_or(0.0F));
    }
    if (ui::icon_button({.icon = previewing_ ? icon::pause : icon::play,
                         .id = "preview",
                         .help = "Preview the animation without physics. Key: Space",
                         .active = true})) {
        toggle_preview(document);
    }
    ImGui::SameLine(0.0F, px(2.0F));
    if (tool(icon::next, "next", "Next key")) {
        go_to(
            neighbour_key(document.scene(), near, document.time(), true).value_or(document.time()));
    }
    if (tool(icon::to_end, "end", "Go to the end")) {
        go_to(timeline.length);
    }
    if (tool(icon::loop, "loop", "Begin again at the end", timeline.loop)) {
        report(document.set_timeline({timeline.length, !timeline.loop}));
    }

    ImGui::SameLine(0.0F, px(12.0F));
    ImGui::SetNextItemWidth(px(74.0F));
    float shown = time;
    if (ImGui::DragFloat("##time", &shown, 0.01F, 0.0F, timeline.length, "%.2f s",
                         ImGuiSliderFlags_AlwaysClamp) &&
        !locked) {
        go_to(shown);
    }
    ImGui::SetItemTooltip("Where the playhead is");
    ImGui::SameLine(0.0F, px(6.0F));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("of");
    ImGui::SameLine(0.0F, px(6.0F));
    ImGui::SetNextItemWidth(px(74.0F));
    float length = timeline.length;
    if (ImGui::DragFloat("##length", &length, 0.05F, 0.1F, scene::max_time, "%.2f s",
                         ImGuiSliderFlags_AlwaysClamp)) {
        report(document.set_timeline({length, timeline.loop}));
    }
    ImGui::SetItemTooltip("How long the animation is");

    same_line_if_fits(px(14.0F), px(216.0F));
    const bool some = !document.selected().empty();
    ImGui::BeginDisabled(!some);
    if (ui::text_button(icon::key_add, "Add key",
                        "Remember where the selected objects are at the playhead. Key: K", some)) {
        report(document.add_keys(document.selected(),
                                 {scene::all_channels.begin(), scene::all_channels.end()}));
    }
    ImGui::SameLine();
    if (ui::text_button(icon::magic, "Ready-made", "Animations to start with")) {
        ImGui::OpenPopup("presets");
    }
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("presets")) {
        for (const auto& [name, preset] :
             {std::pair{"Spin around", Preset::Spin}, std::pair{"Float up and down", Preset::Float},
              std::pair{"Pulse", Preset::Pulse}, std::pair{"Day and night", Preset::Day}}) {
            const scene::Entity last = document.scene().find(document.selection());
            const bool is_sky =
                last != Entity{} && document.scene().components(last).sky.has_value();
            if (preset == Preset::Day && !is_sky) {
                continue;
            }
            if (ImGui::MenuItem(name)) {
                std::vector<AnimationChange> changes;
                for (const EntityId id : document.selected()) {
                    const Entity entity = document.scene().find(id);
                    auto animation = document.scene().components(entity).animation.value_or(
                        scene::AnimationComponent{});
                    auto made =
                        make_preset(preset, document.scene().local(entity), timeline.length);
                    // Leaves the other channels, so that several can be combined.
                    if (!made.position.empty()) {
                        animation.position = std::move(made.position);
                    }
                    if (!made.rotation.empty()) {
                        animation.rotation = std::move(made.rotation);
                    }
                    if (!made.scale.empty()) {
                        animation.scale = std::move(made.scale);
                    }
                    changes.push_back({id, std::move(animation)});
                }
                report(document.set_animations(changes, name));
                previewing_ = false;
                toggle_preview(document);
            }
        }
        ImGui::EndPopup();
    }

    if (!selected_.empty()) {
        same_line_if_fits(px(14.0F), px(190.0F));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", selected_.size() == 1
                                      ? "1 key"
                                      : std::format("{} keys", selected_.size()).c_str());
        ImGui::SameLine();
        draw_key_menu(document);
    }
}

/// The easing and the delete button for the selected keys.
void TimelinePanel::draw_key_menu(Document& document) {
    std::optional<Easing> common;
    for (const KeyRef& key : selected_) {
        const auto& animation =
            document.scene().components(document.scene().find(key.entity)).animation;
        const auto easing = animation ? animation->easing(key.channel, key.time) : std::nullopt;
        if (!common) {
            common = easing;
        } else if (easing != common) {
            common.reset();
            break;
        }
    }
    constexpr std::array names{"Smooth", "Linear", "Hold"}; // As scene::Easing.
    ImGui::SetNextItemWidth(px(96.0F));
    if (ImGui::BeginCombo("##easing",
                          common ? names.at(static_cast<std::size_t>(*common)) : "Mixed")) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto easing = static_cast<Easing>(i);
            if (ImGui::Selectable(names.at(i), common == easing)) {
                apply(document, ease_keys(document.scene(), selected_, easing), "Change easing");
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip(
        "How to get to the next key.\nSmooth starts and stops gently, Hold jumps");
    ImGui::SameLine(0.0F, px(2.0F));
    if (ui::icon_button(
            {.icon = icon::remove, .id = "delete keys", .help = "Delete these keys. Key: Del"})) {
        delete_selected_keys(document);
    }
}

void TimelinePanel::draw_ruler(Document& document, const Scale& scale, ImVec2 low, ImVec2 high,
                               bool locked) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(low, high, ui::packed(ui::colour::bar), px(5.0F));
    ImGui::SetCursorScreenPos(low);
    ImGui::InvisibleButton("ruler", {high.x - low.x, high.y - low.y});
    if (ImGui::IsItemActive() && !locked) {
        previewing_ = false;
        document.set_time(snapped(scale.time(ImGui::GetIO().MousePos.x)));
    }
    list.PushClipRect(low, high, true);
    const float length = document.scene().timeline().length;
    const float step = label_step(scale.pixels_per_second);
    const int parts = 5;
    const auto first = static_cast<int>(std::max(scale.time(low.x), 0.0F) / step);
    for (int i = first; static_cast<float>(i) * step <= length + 1e-3F; ++i) {
        const float time = static_cast<float>(i) * step;
        const float x = scale.x(time);
        if (x > high.x) {
            break;
        }
        list.AddLine({x, high.y - px(8.0F)}, {x, high.y}, ui::packed(ui::colour::quiet));
        const std::string label =
            step < 1.0F ? std::format("{:.2f}", time) : std::format("{:.0f}", time);
        if (x + px(30.0F) < high.x) {
            list.AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.8F,
                         {x + px(4.0F), low.y + px(3.0F)}, ui::packed(ui::colour::quiet),
                         label.c_str());
        }
        for (int part = 1; part < parts; ++part) {
            const float between =
                time + step * static_cast<float>(part) / static_cast<float>(parts);
            if (between < length) {
                list.AddLine({scale.x(between), high.y - px(4.0F)}, {scale.x(between), high.y},
                             ui::packed(ui::faded(ui::colour::quiet, 0.5F)));
            }
        }
    }
    list.PopClipRect();
}

void TimelinePanel::draw_keys(const Document& document, const Scale& scale, const Row& row, float y,
                              float height) {
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float centre = y + height * 0.5F;
    const auto keys = keys_of(document, row);
    if (keys.empty()) {
        return;
    }
    const auto& animation =
        *document.scene().components(document.scene().find(row.entity)).animation;
    const float half = px(3.0F);
    if (row.channel) {
        // The bars show how the value gets from key to key.
        for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
            const Easing easing =
                animation.easing(*row.channel, keys[i].time).value_or(Easing::Smooth);
            const float from = scale.x(keys[i].time);
            const float to = scale.x(keys[i + 1].time);
            const ImU32 colour = ui::packed(ui::faded(ui::colour::key, 0.28F));
            if (easing == Easing::Hold) {
                for (float x = from + px(9.0F); x < to - px(6.0F); x += px(8.0F)) {
                    list.AddLine({x, centre}, {x + px(3.0F), centre}, colour, px(1.5F));
                }
            } else {
                list.AddRectFilled({from, centre - half}, {to, centre + half}, colour,
                                   easing == Easing::Smooth ? half : 0.0F);
            }
        }
    } else {
        const auto [first, last] = std::ranges::minmax(keys, {}, &KeyRef::time);
        list.AddRectFilled({scale.x(first.time), centre - half},
                           {scale.x(last.time), centre + half},
                           ui::packed(ui::faded(ui::colour::key, 0.16F)), half);
    }
    for (const KeyRef& key : keys) {
        const bool selected = is_selected(key);
        draw_diamond(list, {scale.x(key.time), centre}, px(selected ? 6.5F : 5.5F),
                     ui::packed(selected      ? ImVec4{1.0F, 1.0F, 1.0F, 1.0F}
                                : row.channel ? ui::faded(ui::colour::key, 0.85F)
                                              : ui::colour::key),
                     ui::packed(selected ? ui::colour::accent : ImVec4{0.10F, 0.08F, 0.03F, 1.0F}));
    }
}

void TimelinePanel::draw_rows(Document& document, const Scale& scale, float names, bool locked) {
    const std::vector<Row> rows = make_rows(document);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    const bool visible = ImGui::BeginChild(
        "rows", {0.0F, 0.0F}, 0,
        ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift ? ImGuiWindowFlags_NoScrollWithMouse : 0);
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::EndChild();
        return;
    }
    if (rows.empty()) {
        ui::empty_note(icon::timeline,
                       "Select an object and press K to remember where it is. Then move the "
                       "playhead, move the object, and it is animated.");
        ImGui::EndChild();
        return;
    }
    const float height = px(row_height);
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const ImVec2 space = ImGui::GetContentRegionAvail();
    ImDrawList& list = *ImGui::GetWindowDrawList();

    // Names.
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        const float y = corner.y + static_cast<float>(i) * height;
        const bool selected = document.is_selected(row.entity);
        if (!row.channel) {
            list.AddRectFilled({corner.x, y + 1.0F}, {corner.x + space.x, y + height - 1.0F},
                               ui::packed(selected ? ui::faded(ui::colour::accent, 0.13F)
                                                   : ImVec4{1.0F, 1.0F, 1.0F, 0.028F}),
                               px(5.0F));
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetCursorScreenPos({corner.x, y});
        const bool pressed = ImGui::InvisibleButton("name", {names - px(6.0F), height});
        const bool animated =
            document.scene().components(document.scene().find(row.entity)).animation.has_value();
        if (pressed) {
            const bool on_arrow = ImGui::GetIO().MousePos.x < corner.x + px(24.0F);
            if (on_arrow && animated && !row.channel) {
                if (unfolded_.erase(row.entity) == 0) {
                    unfolded_.insert(row.entity);
                }
            } else if (!locked) {
                document.select(row.entity);
                if (row.channel) {
                    selected_ = keys_of(document, row);
                }
            }
        }
        const float text_y = y + (height - ImGui::GetTextLineHeight()) * 0.5F;
        if (!row.channel && animated) {
            list.AddText({corner.x + px(5.0F), text_y}, ui::packed(ui::colour::quiet),
                         unfolded_.contains(row.entity) ? icon::down : icon::right);
        }
        const float indent = px(row.channel ? 42.0F : 26.0F);
        ui::fitted_text(list, {corner.x + indent, text_y}, names - indent - px(8.0F),
                        ui::packed(row.channel ? ui::colour::quiet : ui::colour::text),
                        row.name.empty() ? "(no name)" : row.name.c_str());
        ImGui::PopID();
    }

    // Tracks.
    const float left = corner.x + names;
    const float content = static_cast<float>(rows.size()) * height;
    const float bottom = corner.y + std::max(space.y, content);
    list.PushClipRect({left, ImGui::GetWindowPos().y},
                      {corner.x + space.x, ImGui::GetWindowPos().y + ImGui::GetWindowHeight()},
                      true);
    const float end = scale.x(document.scene().timeline().length);
    list.AddRectFilled({end, corner.y}, {corner.x + space.x, bottom},
                       ui::packed(ui::faded(ui::colour::gap, 0.55F)));
    const float step = label_step(scale.pixels_per_second);
    for (float t = 0.0F; t <= document.scene().timeline().length + 1e-3F; t += step) {
        const float x = scale.x(t);
        if (x >= left && x <= corner.x + space.x) {
            list.AddLine({x, corner.y}, {x, bottom}, ui::packed({1.0F, 1.0F, 1.0F, 0.04F}));
        }
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        draw_keys(document, scale, rows[i], corner.y + static_cast<float>(i) * height, height);
    }
    ImGui::SetCursorScreenPos({left, corner.y});
    ImGui::InvisibleButton("tracks",
                           {std::max(space.x - names, 1.0F), std::max(bottom - corner.y, 1.0F)},
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (!locked) {
        use_mouse(document, scale, rows, corner.y, height);
    }
    list.PopClipRect();
    ImGui::EndChild();
}

void TimelinePanel::use_mouse(Document& document, const Scale& scale, const std::vector<Row>& rows,
                              float top, float height) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    const auto row_at = [&](float y) -> const Row* {
        const auto index = static_cast<std::ptrdiff_t>(std::floor((y - top) / height));
        return index >= 0 && index < std::ssize(rows) ? &rows[static_cast<std::size_t>(index)]
                                                      : nullptr;
    };
    const Row* row = row_at(mouse.y);
    // All keys under the mouse. In the row of an entity, that is one for each channel.
    std::vector<KeyRef> under;
    if (row != nullptr && ImGui::IsItemHovered()) {
        float nearest = px(8.0F);
        const auto keys = keys_of(document, *row);
        std::optional<float> time;
        for (const KeyRef& key : keys) {
            if (const float distance = std::abs(scale.x(key.time) - mouse.x); distance < nearest) {
                nearest = distance;
                time = key.time;
            }
        }
        for (const KeyRef& key : keys) {
            if (time && std::abs(key.time - *time) < scene::same_time) {
                under.push_back(key);
            }
        }
    }
    if (!under.empty()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!drag_) {
            ImGui::SetTooltip("%.2f s", static_cast<double>(under.front().time));
        }
    }

    const bool add = io.KeyCtrl || io.KeyShift;
    const bool left = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    const bool right = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    if (left || right) {
        previewing_ = false;
        const bool all_selected =
            !under.empty() &&
            std::ranges::all_of(under, [&](const KeyRef& k) { return is_selected(k); });
        if (!under.empty()) {
            if (!add && !all_selected) {
                selected_.clear();
            }
            for (const KeyRef& key : under) {
                if (!is_selected(key)) {
                    selected_.push_back(key);
                }
            }
            if (left) {
                drag_.emplace(document.scene(), selected_, under.front().time, mouse.x);
            } else {
                ImGui::OpenPopup("key menu");
            }
        } else if (left && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && row != nullptr) {
            // A new key on the way that is there already.
            const Entity entity = document.scene().find(row->entity);
            auto animation =
                document.scene().components(entity).animation.value_or(scene::AnimationComponent{});
            const float time =
                std::clamp(snapped(scale.time(mouse.x)), 0.0F, document.scene().timeline().length);
            const scene::Transform value = animation.sample(document.scene().local(entity), time);
            const bool nothing_yet = animation.empty();
            KeyEdit edit;
            for (const Channel channel : scene::all_channels) {
                if (row->channel ? *row->channel == channel
                                 : nothing_yet || animation.animates(channel)) {
                    animation.set_key(channel, time, value);
                    edit.keys.push_back({row->entity, channel, time});
                }
            }
            edit.changes.push_back({row->entity, std::move(animation)});
            apply(document, std::move(edit), "Add keys");
        } else if (left) {
            box_from_ = mouse;
        }
    }

    if (drag_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            document.cancel_gesture();
            selected_ = drag_->keys;
            drag_.reset();
        } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            drag_.reset();
        } else if (drag_->moved || std::abs(mouse.x - drag_->mouse) > px(3.0F)) {
            drag_->moved = true;
            const float wanted =
                drag_->grabbed + (mouse.x - drag_->mouse) / scale.pixels_per_second;
            const float to = std::clamp(snapped(wanted), 0.0F, document.scene().timeline().length);
            apply(document, move_keys(drag_->before, drag_->keys, to - drag_->grabbed),
                  "Move keys");
            ImGui::SetTooltip("%.2f s", static_cast<double>(to));
        }
    }
    if (box_from_) {
        const ImVec2 low{std::min(box_from_->x, mouse.x), std::min(box_from_->y, mouse.y)};
        const ImVec2 high{std::max(box_from_->x, mouse.x), std::max(box_from_->y, mouse.y)};
        if (!add) {
            selected_.clear();
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const float y = top + (static_cast<float>(i) + 0.5F) * height;
            for (const KeyRef& key : keys_of(document, rows[i])) {
                const float x = scale.x(key.time);
                if (x >= low.x && x <= high.x && y >= low.y && y <= high.y && !is_selected(key)) {
                    selected_.push_back(key);
                }
            }
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            ImDrawList& list = *ImGui::GetWindowDrawList();
            list.AddRectFilled(low, high, ui::packed(ui::faded(ui::colour::accent, 0.14F)));
            list.AddRect(low, high, ui::packed(ui::faded(ui::colour::accent, 0.7F)));
        } else {
            box_from_.reset();
        }
    }
    if (ImGui::BeginPopup("key menu")) {
        for (const auto& [name, easing] :
             {std::pair{"Smooth", Easing::Smooth}, std::pair{"Linear", Easing::Linear},
              std::pair{"Hold", Easing::Hold}}) {
            if (ImGui::MenuItem(name)) {
                apply(document, ease_keys(document.scene(), selected_, easing), "Change easing");
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Delete", "Del")) {
            delete_selected_keys(document);
        }
        ImGui::EndPopup();
    }
}

} // namespace nf::editor
