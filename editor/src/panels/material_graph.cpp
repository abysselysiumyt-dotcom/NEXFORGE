// SPDX-License-Identifier: Apache-2.0
#include "panels/material_graph.hpp"

#include "imgui_layer.hpp"
#include "nexforge/core/file.hpp"
#include "ui/icons.hpp"
#include "ui/widgets.hpp"

#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <vector>

namespace nf::editor {
namespace {

using material::Category;
using material::Graph;
using material::Link;
using material::Node;
using material::NodeId;
using material::NodeType;
using material::Pin;

constexpr float least_zoom = 0.2F;
constexpr float most_zoom = 2.0F;
constexpr float dot_radius = 4.5F;

bool is_comment(const Node& node) { return node.type == &material::comment_type(); }

/// By how many numbers a pin has, so that one sees what fits.
ImVec4 pin_colour(int size) {
    switch (size) {
    case material::texture_size:
        return {0.35F, 0.60F, 1.00F, 1.0F};
    case 1:
        return {0.62F, 0.82F, 0.50F, 1.0F};
    case 2:
        return {0.40F, 0.82F, 0.80F, 1.0F};
    case 3:
        return {1.00F, 0.82F, 0.32F, 1.0F};
    case 4:
        return {0.86F, 0.56F, 0.95F, 1.0F};
    default:
        return {0.86F, 0.88F, 0.92F, 1.0F};
    }
}

/// Red, green and blue have their own colour.
ImVec4 pin_colour(const Pin& pin) {
    if (pin.size == 1 && pin.key == "r") {
        return {1.0F, 0.20F, 0.16F, 1.0F};
    }
    if (pin.size == 1 && pin.key == "g") {
        return {0.20F, 0.95F, 0.25F, 1.0F};
    }
    if (pin.size == 1 && pin.key == "b") {
        return {0.25F, 0.38F, 1.0F, 1.0F};
    }
    return pin_colour(pin.size);
}

std::string lower(std::string_view text) {
    std::string result;
    for (const char c : text) {
        result += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

/// Short, as it fits into a node.
std::string short_number(float number) {
    std::string text = std::format("{:.3f}", number);
    while (text.ends_with('0')) {
        text.pop_back();
    }
    if (text.ends_with('.')) {
        text.pop_back();
    }
    return text == "-0" ? "0" : text;
}

ImU32 swatch(Vec4 value) {
    const Vec3 shown = srgb_from_linear({value.x, value.y, value.z});
    const auto part = [](float v) { return std::clamp(v, 0.0F, 1.0F); };
    return ui::packed({part(shown.x), part(shown.y), part(shown.z), 1.0F});
}

/// Keys that add a node at the mouse when one clicks while holding them, as in Unreal.
struct HeldKey {
    ImGuiKey key;
    std::string_view type;
};
constexpr std::array held_keys{HeldKey{ImGuiKey_1, "number"},      HeldKey{ImGuiKey_2, "vector2"},
                               HeldKey{ImGuiKey_3, "colour"},      HeldKey{ImGuiKey_A, "add"},
                               HeldKey{ImGuiKey_M, "multiply"},    HeldKey{ImGuiKey_D, "divide"},
                               HeldKey{ImGuiKey_E, "power"},       HeldKey{ImGuiKey_L, "mix"},
                               HeldKey{ImGuiKey_O, "one_minus"},   HeldKey{ImGuiKey_T, "picture"},
                               HeldKey{ImGuiKey_U, "coordinates"}, HeldKey{ImGuiKey_P, "scroll"},
                               HeldKey{ImGuiKey_N, "normalise"},   HeldKey{ImGuiKey_S, "number"}};

void curve(ImDrawList& list, ImVec2 a, ImVec2 b, ImU32 colour, float scale, float thickness) {
    const float reach = std::clamp(std::abs(b.x - a.x) * 0.5F + std::abs(b.y - a.y) * 0.1F,
                                   24.0F * scale, 220.0F * scale);
    list.AddBezierCubic(a, {a.x + reach, a.y}, {b.x - reach, b.y}, b, colour, thickness);
}

} // namespace

ImVec4 colour_of(Category category) {
    switch (category) {
    case Category::Output:
        return {0.46F, 0.33F, 0.25F, 1.0F};
    case Category::Pictures:
        return {0.10F, 0.42F, 0.55F, 1.0F};
    case Category::Values:
        return {0.29F, 0.52F, 0.16F, 1.0F};
    case Category::Surface:
        return {0.58F, 0.16F, 0.15F, 1.0F};
    case Category::Patterns:
        return {0.42F, 0.25F, 0.64F, 1.0F};
    case Category::Maths:
        return {0.24F, 0.40F, 0.27F, 1.0F};
    case Category::Vectors:
        return {0.22F, 0.34F, 0.58F, 1.0F};
    case Category::Colours:
        return {0.60F, 0.38F, 0.10F, 1.0F};
    case Category::Other:
        break;
    }
    return {0.35F, 0.37F, 0.42F, 1.0F};
}

ImVec2 MaterialGraphView::to_screen(Vec2 p) const {
    return {low_.x + (p.x - corner_.x) * scale_, low_.y + (p.y - corner_.y) * scale_};
}
Vec2 MaterialGraphView::to_graph(ImVec2 p) const {
    return {corner_.x + (p.x - low_.x) / scale_, corner_.y + (p.y - low_.y) / scale_};
}

std::optional<MaterialGraphView::PinAt> MaterialGraphView::pin_under(const MaterialEditor& editor,
                                                                     ImVec2 mouse) const {
    // Larger than the dots, or else they would be hard to hit when they are small.
    const float reach = std::max(11.0F * scale_, ui::px(7.0F));
    std::optional<PinAt> nearest;
    float best = reach;
    for (const Node& node : editor.graph().nodes()) {
        if (is_comment(node)) {
            continue;
        }
        for (const bool input : {true, false}) {
            const auto& pins = input ? node.type->inputs : node.type->outputs;
            for (std::size_t i = 0; i < pins.size(); ++i) {
                const ImVec2 at = to_screen(pin_place(editor.graph(), node, input, i));
                const float distance = std::hypot(at.x - mouse.x, at.y - mouse.y);
                if (pins[i].linkable && distance < best &&
                    pin_visible(editor.graph(), node, input, i)) {
                    best = distance;
                    nearest = PinAt{node.id, i, input};
                }
            }
        }
    }
    return nearest;
}

NodeId MaterialGraphView::node_under(const MaterialEditor& editor, ImVec2 mouse) const {
    const Vec2 place = to_graph(mouse);
    NodeId found = 0;
    for (const Node& node : editor.graph().nodes()) { // The last one is in front.
        if (!is_comment(node) && rect_of(editor.graph(), node).contains(place)) {
            found = node.id;
        }
    }
    if (found != 0) {
        return found;
    }
    for (const Node& node : editor.graph().nodes()) {
        NodeRect title = rect_of(editor.graph(), node);
        title.high.y = title.low.y + node_title_height;
        if (is_comment(node) && title.contains(place)) {
            found = node.id;
        }
    }
    return found;
}

NodeId MaterialGraphView::arrow_under(const MaterialEditor& editor, ImVec2 mouse) const {
    const Vec2 place = to_graph(mouse);
    const Node* node = editor.graph().find(node_under(editor, mouse));
    if (node == nullptr || is_comment(*node) || is_compact(*node)) {
        return 0;
    }
    const NodeRect rect = rect_of(editor.graph(), *node);
    return place.x >= rect.high.x - 26.0F && place.y <= rect.low.y + node_title_height ? node->id
                                                                                       : 0;
}

void MaterialGraphView::fit(const MaterialEditor& editor) {
    const bool only_selected = wanted_ == Wanted::Selected && !editor.selection().empty();
    wanted_ = Wanted::Nothing;
    constexpr float far = std::numeric_limits<float>::max();
    Vec2 low{far, far};
    Vec2 high{-far, -far};
    for (const Node& node : editor.graph().nodes()) {
        if (only_selected && !editor.selected(node.id)) {
            continue;
        }
        const NodeRect own = rect_of(editor.graph(), node);
        low = {std::min(low.x, own.low.x), std::min(low.y, own.low.y)};
        high = {std::max(high.x, own.high.x), std::max(high.y, own.high.y)};
    }
    constexpr float edge = 40.0F;
    const float width = size_.x / ui::px(1.0F);
    const float height = size_.y / ui::px(1.0F);
    zoom_ = std::clamp(
        std::min(width / (high.x - low.x + 2.0F * edge), height / (high.y - low.y + 2.0F * edge)),
        least_zoom, 1.0F);
    corner_ = {(low.x + high.x - width / zoom_) * 0.5F, (low.y + high.y - height / zoom_) * 0.5F};
}

void MaterialGraphView::draw_background(ImDrawList& list) const {
    const ImVec2 high{low_.x + size_.x, low_.y + size_.y};
    list.AddRectFilled(low_, high, IM_COL32(20, 21, 25, 255));
    for (const float step : {16.0F, 128.0F}) {
        const float gap = step * scale_;
        if (gap < 7.0F) {
            continue;
        }
        const ImU32 colour = step > 100.0F ? IM_COL32(8, 9, 11, 255) : IM_COL32(27, 29, 34, 255);
        const auto first = [&](float corner) {
            return -std::fmod(std::fmod(corner, step) + step, step) * scale_;
        };
        for (float x = first(corner_.x); x < size_.x; x += gap) {
            list.AddLine({low_.x + x, low_.y}, {low_.x + x, high.y}, colour);
        }
        for (float y = first(corner_.y); y < size_.y; y += gap) {
            list.AddLine({low_.x, low_.y + y}, {high.x, low_.y + y}, colour);
        }
    }
}

void MaterialGraphView::draw_links(ImDrawList& list, const MaterialEditor& editor) const {
    const Graph& graph = editor.graph();
    for (const Link& link : graph.links()) {
        const Node& from = *graph.find(link.from);
        const Node& to = *graph.find(link.to);
        const bool strong = editor.selected(from.id) || editor.selected(to.id);
        const bool used = material::input_used(graph, to, link.input);
        const ImVec4 colour = pin_colour(from.type->outputs[link.output]);
        curve(list, to_screen(pin_place(graph, from, false, link.output)),
              to_screen(pin_place(graph, to, true, link.input)),
              ui::packed({colour.x, colour.y, colour.z,
                          !used    ? 0.14F
                          : strong ? 1.0F
                                   : 0.62F}),
              scale_, std::max((strong ? 2.8F : 2.0F) * scale_, 1.0F));
    }
    if (doing_ == Doing::Linking) {
        if (const Node* node = graph.find(link_from_.node)) {
            const ImVec2 end = to_screen(pin_place(graph, *node, link_from_.input, link_from_.pin));
            ImVec2 mouse = ImGui::GetMousePos();
            if (hovered_pin_ && hovered_pin_->input != link_from_.input) {
                mouse = to_screen(pin_place(graph, *graph.find(hovered_pin_->node),
                                            hovered_pin_->input, hovered_pin_->pin));
            }
            curve(list, link_from_.input ? mouse : end, link_from_.input ? end : mouse,
                  ui::packed(ui::colour::text), scale_, std::max(2.5F * scale_, 1.0F));
        }
    }
}

void MaterialGraphView::draw_comment(ImDrawList& list, const MaterialEditor& editor,
                                     const Node& node) const {
    const NodeRect rect = rect_of(editor.graph(), node);
    const ImVec2 low = to_screen(rect.low);
    const ImVec2 high = to_screen(rect.high);
    const float title = node_title_height * scale_;
    const float round = 5.0F * scale_;
    list.AddRectFilled(low, high, IM_COL32(150, 156, 170, 16), round);
    list.AddRectFilled(low, {high.x, low.y + title}, IM_COL32(150, 156, 170, 46), round,
                       ImDrawFlags_RoundTop);
    list.AddRect(low, high,
                 editor.selected(node.id) ? ui::packed(ui::colour::symbol)
                                          : IM_COL32(150, 156, 170, 90),
                 round, editor.selected(node.id) ? 2.0F : 1.0F);
    const float letters = ImGui::GetFontSize() * zoom_;
    list.PushClipRect(low, {high.x - 4.0F * scale_, low.y + title}, true);
    list.AddText(ui::bold() != nullptr ? ui::bold() : ImGui::GetFont(), letters,
                 {low.x + 9.0F * scale_, low.y + (title - letters) * 0.5F},
                 ui::packed(ui::colour::text), node.text.c_str());
    list.PopClipRect();
    const float corner = 12.0F * scale_; // To pull it larger.
    list.AddTriangleFilled({high.x, high.y - corner}, high, {high.x - corner, high.y},
                           IM_COL32(150, 156, 170, 130));
}

void MaterialGraphView::draw_node(ImDrawList& list, const MaterialEditor& editor,
                                  MaterialCache& cache, const Node& node,
                                  const std::string& problem) const {
    const Graph& graph = editor.graph();
    const NodeType& type = *node.type;
    const NodeRect rect = rect_of(editor.graph(), node);
    const ImVec2 low = to_screen(rect.low);
    const ImVec2 high = to_screen(rect.high);
    if (high.x < low_.x || high.y < low_.y || low.x > low_.x + size_.x ||
        low.y > low_.y + size_.y) {
        return;
    }
    const float round = 6.0F * scale_;
    const float title = node_title_height * scale_;
    const float letters = ImGui::GetFontSize() * zoom_;
    const bool legible = letters >= 5.0F;
    ImFont* font = ImGui::GetFont();

    // The body, with a shadow and a coloured title.
    list.AddRectFilled({low.x + 3.0F * scale_, low.y + 4.0F * scale_},
                       {high.x + 3.0F * scale_, high.y + 4.0F * scale_}, IM_COL32(0, 0, 0, 90),
                       round);
    list.AddRectFilled(low, high, IM_COL32(17, 19, 24, 244), round);
    const ImVec4 tint = colour_of(type.category);
    list.AddRectFilled(low, {high.x, low.y + title}, ui::packed(tint), round, ImDrawFlags_RoundTop);
    // Fades to the right, which leaves room for the eye.
    list.AddRectFilledMultiColor({low.x + (high.x - low.x) * 0.45F, low.y + 1.0F},
                                 {high.x - 1.0F, low.y + title}, IM_COL32(17, 19, 24, 0),
                                 IM_COL32(17, 19, 24, 130), IM_COL32(17, 19, 24, 130),
                                 IM_COL32(17, 19, 24, 0));

    const auto text = [&](ImVec2 at, std::string_view words, ImVec4 colour) {
        if (legible) {
            list.AddText(font, letters, at, ui::packed(colour), words.data(),
                         words.data() + words.size());
        }
    };
    const auto width = [&](std::string_view words) {
        return font
            ->CalcTextSizeA(letters, std::numeric_limits<float>::max(), 0.0F, words.data(),
                            words.data() + words.size())
            .x;
    };
    list.PushClipRect(low, high, true);
    const bool output = &type == &material::output_type();
    const std::string heading = is_compact(node) ? short_number(node.values[0].x)
                                : output         ? name_
                                                 : std::string(type.name);
    text({low.x + 10.0F * scale_, low.y + (title - letters) * 0.5F}, heading, ui::colour::text);
    if (!is_compact(node) && legible) { // Hides what is not connected, or shows it again.
        const ImVec2 middle{high.x - 14.0F * scale_, low.y + title * 0.5F};
        const float half = 4.5F * scale_;
        const float tip = node.collapsed ? half * 0.8F : -half * 0.8F;
        list.AddTriangleFilled({middle.x - half, middle.y - tip}, {middle.x + half, middle.y - tip},
                               {middle.x, middle.y + tip}, IM_COL32(235, 238, 245, 200));
    }

    const auto dot = [&](bool input, std::size_t i, const Pin& pin, bool linked, bool used = true) {
        const ImVec2 at = to_screen(pin_place(editor.graph(), node, input, i));
        const ImVec4 strong = pin_colour(pin);
        const ImU32 colour = ui::packed(
            used ? strong : ImVec4{strong.x * 0.3F, strong.y * 0.3F, strong.z * 0.3F, 1.0F});
        const float radius = dot_radius * scale_;
        const bool near = hovered_pin_ == PinAt{node.id, i, input};
        if (near) {
            list.AddCircleFilled(at, radius * 2.0F, ui::packed(ui::faded(pin_colour(pin), 0.35F)));
        }
        if (linked) {
            list.AddCircleFilled(at, radius, colour);
        } else {
            list.AddCircleFilled(at, radius, IM_COL32(8, 9, 11, 255));
            list.AddCircle(at, radius, colour, 0, std::max(1.4F * scale_, 1.0F));
        }
        return at;
    };
    for (std::size_t i = 0; i < type.inputs.size(); ++i) {
        const Pin& pin = type.inputs[i];
        if (!pin_visible(graph, node, true, i)) {
            continue;
        }
        const bool linked = graph.link_to(node.id, i) != nullptr;
        const bool used = material::input_used(graph, node, i);
        const std::string_view label =
            output ? material::output_pin(graph.settings, pin.key).name : pin.name;
        ImVec2 at = to_screen(pin_place(graph, node, true, i));
        if (pin.linkable) {
            at = dot(true, i, pin, linked, used);
        }
        float x = at.x + (pin.linkable ? 10.0F : -2.0F) * scale_;
        const float y = at.y - letters * 0.5F;
        const ImVec4 off{0.30F, 0.32F, 0.37F, 1.0F};
        text({x, y}, label, !used ? off : linked || output ? ui::colour::text : ui::colour::quiet);
        if (linked || !used || pin.edit == Pin::Edit::None) {
            continue;
        }
        x += width(label) + 7.0F * scale_;
        if (pin.edit == Pin::Edit::Colour) {
            const float half = 6.5F * scale_;
            list.AddRectFilled({x, at.y - half}, {x + 3.4F * half, at.y + half},
                               swatch(node.values[i]), 2.0F * scale_);
            list.AddRect({x, at.y - half}, {x + 3.4F * half, at.y + half},
                         IM_COL32(255, 255, 255, 60), 2.0F * scale_);
            continue;
        }
        const Vec4 v = node.values[i];
        const std::array numbers{v.x, v.y, v.z, v.w};
        std::string shown;
        // An index of refraction is one number, although its pin takes two.
        const int count = pin.edit == Pin::Edit::Vector ? pin.size : 1;
        if (pin.key == "offset" && v.x == 0.0F && v.y == 0.0F && v.z == 0.0F) {
            continue;
        }
        for (int k = 0; k < count; ++k) {
            shown += (k > 0 ? ", " : "") + short_number(numbers.at(static_cast<std::size_t>(k)));
        }
        text({x, y}, shown, {0.66F, 0.80F, 1.0F, 1.0F});
    }
    for (std::size_t i = 0; i < type.outputs.size(); ++i) {
        const Pin& pin = type.outputs[i];
        if (!pin_visible(graph, node, false, i)) {
            continue;
        }
        const bool linked = std::ranges::any_of(graph.links(), [&](const Link& link) {
            return link.from == node.id && link.output == i;
        });
        const ImVec2 at = dot(false, i, pin, linked);
        text({at.x - 10.0F * scale_ - width(pin.name), at.y - letters * 0.5F}, pin.name,
             ui::colour::quiet);
    }
    if (const auto place = thumbnail_of(graph, node)) {
        const ImVec2 corner = to_screen(place->low);
        const ImVec2 end = to_screen(place->high);
        const float side = end.x - corner.x;
        list.AddRectFilled(corner, end, IM_COL32(38, 41, 49, 255), 3.0F * scale_);
        if (const auto picture = cache.picture(node)) {
            list.AddImage(ImTextureRef(ImGuiLayer::texture_id(*picture)), corner, end);
        } else {
            const float large = 30.0F * scale_;
            list.AddText(font, large,
                         {corner.x + (side - large) * 0.5F, corner.y + (side - large) * 0.5F},
                         ui::packed(ui::faded(ui::colour::quiet, 0.5F)), icon::image);
        }
    }
    list.PopClipRect();

    const bool selected = editor.selected(node.id);
    if (selected || !problem.empty()) {
        list.AddRect({low.x - 1.0F, low.y - 1.0F}, {high.x + 1.0F, high.y + 1.0F},
                     ui::packed(problem.empty() ? ui::colour::symbol : ui::colour::error), round,
                     std::max(2.0F * scale_, 1.5F));
    } else {
        list.AddRect(low, high, IM_COL32(0, 0, 0, 200), round);
    }
    if (!problem.empty() && legible) {
        const float wrap = (high.x - low.x) * 1.2F;
        const ImVec2 space = font->CalcTextSizeA(letters, wrap, wrap, problem.c_str());
        const ImVec2 at{low.x, high.y + 5.0F * scale_};
        list.AddRectFilled(at, {at.x + space.x + 14.0F * scale_, at.y + space.y + 8.0F * scale_},
                           IM_COL32(110, 24, 20, 240), 4.0F * scale_);
        list.AddText(font, letters, {at.x + 7.0F * scale_, at.y + 4.0F * scale_},
                     ui::packed(ui::colour::text), problem.c_str(), nullptr, wrap);
    }
}

void MaterialGraphView::add_by_key(MaterialEditor& editor, Vec2 place, bool& done) {
    for (const HeldKey& held : held_keys) {
        if (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyDown(held.key)) {
            (void)editor.add(*material::find_type(held.type), place);
            done = true;
            return;
        }
    }
}

void MaterialGraphView::finish_link(MaterialEditor& editor, ImVec2 mouse) {
    const auto target = pin_under(editor, mouse);
    if (!target) {
        if (node_under(editor, mouse) == 0) { // Into the empty space: what should be there?
            open_end_ = MaterialEditor::OpenEnd{link_from_.node, link_from_.pin, link_from_.input};
            menu_place_ = to_graph(mouse);
            menu_wanted_ = true;
        }
        return;
    }
    if (target->input == link_from_.input) {
        if (*target != link_from_) {
            message_ = "Connect an output on the right of a node with an input on the left";
        }
        return;
    }
    const PinAt& from = link_from_.input ? *target : link_from_;
    const PinAt& to = link_from_.input ? link_from_ : *target;
    if (const Status done = editor.connect({from.node, from.pin, to.node, to.pin}); !done) {
        message_ = done.error().message;
    }
}

void MaterialGraphView::handle_mouse(MaterialEditor& editor, bool hovered) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    hovered_pin_ = hovered || doing_ == Doing::Linking ? pin_under(editor, mouse) : std::nullopt;
    if (hovered && io.MouseWheel != 0.0F) {
        // What is under the mouse stays there.
        const Vec2 before = to_graph(mouse);
        zoom_ = std::clamp(zoom_ * std::pow(1.15F, io.MouseWheel), least_zoom, most_zoom);
        scale_ = zoom_ * ui::px(1.0F);
        const Vec2 after = to_graph(mouse);
        corner_ = {corner_.x + before.x - after.x, corner_.y + before.y - after.y};
    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        from_ = mouse;
        from_graph_ = to_graph(mouse);
        const NodeId under = node_under(editor, mouse);
        if (const NodeId arrow = hovered_pin_ ? 0 : arrow_under(editor, mouse); arrow != 0) {
            editor.change("Show pins", [&](Graph& graph) {
                graph.find(arrow)->collapsed = !graph.find(arrow)->collapsed;
            });
        } else if (hovered_pin_ && io.KeyAlt) { // As in Unreal: takes away all lines of a pin.
            editor.change("Disconnect", [&](Graph& graph) {
                const std::vector<Link> links = graph.links();
                for (const Link& link : links) {
                    if (hovered_pin_->input
                            ? link.to == hovered_pin_->node && link.input == hovered_pin_->pin
                            : link.from == hovered_pin_->node && link.output == hovered_pin_->pin) {
                        graph.disconnect(link.to, link.input);
                    }
                }
            });
        } else if (hovered_pin_) {
            doing_ = Doing::Linking;
            link_from_ = *hovered_pin_;
            const Link* old = hovered_pin_->input
                                  ? editor.graph().link_to(hovered_pin_->node, hovered_pin_->pin)
                                  : nullptr;
            if (old != nullptr) { // Takes the end of the line off.
                link_from_ = {old->from, old->output, false};
                editor.change("Disconnect", [&](Graph& graph) {
                    graph.disconnect(hovered_pin_->node, hovered_pin_->pin);
                });
            }
        } else {
            for (const Node& node : editor.graph().nodes()) {
                const ImVec2 end = to_screen(rect_of(editor.graph(), node).high);
                if (is_comment(node) && std::abs(mouse.x - end.x) < 14.0F * scale_ &&
                    std::abs(mouse.y - end.y) < 14.0F * scale_) {
                    doing_ = Doing::Resizing;
                    resizing_ = node.id;
                }
            }
            if (doing_ == Doing::Resizing) {
                editor.select({resizing_});
            } else if (under != 0) {
                std::set<NodeId> selection = editor.selection();
                if (io.KeyCtrl || io.KeyShift) {
                    if (selection.erase(under) == 0) {
                        selection.insert(under);
                    }
                } else if (!selection.contains(under)) {
                    selection = {under};
                }
                editor.select(selection);
                doing_ = Doing::Moving;
            } else {
                bool added = false;
                add_by_key(editor, from_graph_, added);
                if (!added) {
                    doing_ = Doing::Selecting;
                    selected_before_ =
                        io.KeyCtrl || io.KeyShift ? editor.selection() : std::set<NodeId>{};
                    editor.select(selected_before_);
                }
            }
        }
    } else if (ImGui::IsItemClicked(ImGuiMouseButton_Right) ||
               ImGui::IsItemClicked(ImGuiMouseButton_Middle)) {
        from_ = mouse;
        doing_ = Doing::Panning;
    }

    const float moved = std::hypot(mouse.x - from_.x, mouse.y - from_.y);
    const Vec2 way{io.MouseDelta.x / scale_, io.MouseDelta.y / scale_};
    switch (doing_) {
    case Doing::Moving:
        if (moved > ui::px(3.0F) && (way.x != 0.0F || way.y != 0.0F)) {
            editor.move_selected(way);
        }
        break;
    case Doing::Resizing:
        editor.change("Resize", [&](Graph& graph) {
            if (Node* node = graph.find(resizing_)) {
                node->size = {std::max(node->size.x + way.x, 80.0F),
                              std::max(node->size.y + way.y, 50.0F)};
            }
        });
        break;
    case Doing::Selecting: {
        const Vec2 now = to_graph(mouse);
        std::set<NodeId> selection =
            editor.nodes_in({{std::min(now.x, from_graph_.x), std::min(now.y, from_graph_.y)},
                             {std::max(now.x, from_graph_.x), std::max(now.y, from_graph_.y)}});
        selection.insert(selected_before_.begin(), selected_before_.end());
        editor.select(std::move(selection));
        break;
    }
    case Doing::Panning:
        corner_ = {corner_.x - way.x, corner_.y - way.y};
        break;
    case Doing::Linking:
    case Doing::Nothing:
        break;
    }

    const bool panning = doing_ == Doing::Panning;
    const bool held = panning ? ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
                                    ImGui::IsMouseDown(ImGuiMouseButton_Middle)
                              : ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (doing_ != Doing::Nothing && !held) {
        const Doing done = std::exchange(doing_, Doing::Nothing);
        if (done == Doing::Linking) {
            finish_link(editor, mouse);
        } else if (done == Doing::Panning && moved < ui::px(4.0F) &&
                   ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
            open_end_.reset();
            menu_place_ = to_graph(mouse);
            menu_wanted_ = true;
        } else if (done == Doing::Moving && moved <= ui::px(3.0F) && !io.KeyCtrl && !io.KeyShift) {
            if (const NodeId under = node_under(editor, mouse); under != 0) {
                editor.select({under}); // A click on one of several means only that one.
            }
        }
        editor.end_gesture();
    }
}

void MaterialGraphView::draw_menu(MaterialEditor& editor) {
    constexpr const char* name = "add node";
    if (std::exchange(menu_wanted_, false)) {
        search_.clear();
        ImGui::OpenPopup(name);
    }
    ImGui::SetNextWindowSize({ui::px(290.0F), ui::px(380.0F)});
    if (!ImGui::BeginPopup(name, ImGuiWindowFlags_NoMove)) {
        return;
    }
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-0.001F);
    const bool enter = ImGui::InputTextWithHint("##search", "Search nodes", &search_,
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    const std::string wanted = lower(search_);
    const NodeType* chosen = nullptr;
    const NodeType* first = nullptr;
    if (ImGui::BeginChild("list")) {
        for (int c = 1; c < material::category_count; ++c) {
            const auto category = static_cast<Category>(c);
            bool titled = false;
            for (const NodeType& type : material::node_types()) {
                const bool matches = lower(type.name).find(wanted) != std::string::npos ||
                                     lower(type.help).find(wanted) != std::string::npos ||
                                     type.key.find(wanted) != std::string_view::npos;
                if (type.category != category || !matches ||
                    (open_end_ && &type == &material::comment_type())) {
                    continue;
                }
                if (!std::exchange(titled, true)) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::colour::quiet);
                    ImGui::SeparatorText(std::string(material::name_of(category)).c_str());
                    ImGui::PopStyleColor();
                }
                // What begins with the words is more likely meant.
                if (first == nullptr || (!wanted.empty() && lower(type.name).starts_with(wanted) &&
                                         !lower(first->name).starts_with(wanted))) {
                    first = &type;
                }
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const float line = ImGui::GetTextLineHeight();
                ImGui::GetWindowDrawList()->AddRectFilled(
                    {at.x + ui::px(4.0F), at.y + line * 0.2F},
                    {at.x + ui::px(13.0F), at.y + line * 0.85F}, ui::packed(colour_of(category)),
                    ui::px(2.0F));
                ImGui::Indent(ui::px(20.0F));
                if (ImGui::Selectable(std::format("{}##{}", type.name, type.key).c_str())) {
                    chosen = &type;
                }
                if (!type.help.empty()) {
                    ImGui::SetItemTooltip("%s", std::string(type.help).c_str());
                }
                ImGui::Unindent(ui::px(20.0F));
            }
        }
        if (first == nullptr) {
            ImGui::TextDisabled("Nothing has this name");
        }
    }
    ImGui::EndChild();
    if (enter) {
        chosen = first;
    }
    if (chosen != nullptr) {
        if (chosen == &material::comment_type()) {
            (void)editor.add_comment(menu_place_);
        } else {
            (void)editor.add(*chosen, menu_place_, open_end_);
        }
        open_end_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void MaterialGraphView::keys(MaterialEditor& editor) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || doing_ != Doing::Nothing) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        editor.delete_selected();
    }
    if (!io.KeyCtrl && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            show_all(true);
        } else if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
            show_all();
        } else if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
            (void)editor.add_comment(to_graph(io.MousePos));
        }
    }
}

void MaterialGraphView::draw(MaterialEditor& editor, MaterialCache& cache,
                             const MaterialCache::Material* material, const std::string& name) {
    name_ = name;
    low_ = ImGui::GetCursorScreenPos();
    size_ = ImGui::GetContentRegionAvail();
    size_ = {std::max(size_.x, 1.0F), std::max(size_.y, 1.0F)};
    if (wanted_ != Wanted::Nothing && size_.x > ui::px(80.0F)) {
        fit(editor);
    }
    scale_ = zoom_ * ui::px(1.0F);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("graph", size_,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    handle_mouse(editor, ImGui::IsItemHovered());
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(picture_payload)) {
            drop_ = Drop{path_from_utf8({static_cast<const char*>(payload->Data),
                                         static_cast<std::size_t>(payload->DataSize)}),
                         to_graph(ImGui::GetMousePos())};
        }
        ImGui::EndDragDropTarget();
    }

    std::map<NodeId, std::string> problems;
    if (material != nullptr) {
        for (const auto& problem : material->problems) {
            problems.emplace(problem.node, problem.text);
        }
    }
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.PushClipRect(low_, {low_.x + size_.x, low_.y + size_.y}, true);
    draw_background(list);
    {
        ImFont* font = ui::bold() != nullptr ? ui::bold() : ImGui::GetFont();
        const float large = ui::px(46.0F);
        const ImVec2 space = font->CalcTextSizeA(large, 1e9F, 0.0F, "MATERIAL");
        list.AddText(
            font, large,
            {low_.x + size_.x - space.x - ui::px(16.0F), low_.y + size_.y - space.y - ui::px(6.0F)},
            IM_COL32(150, 156, 170, 26), "MATERIAL");
        const std::string zoom = std::format("Zoom {:.0f}%", static_cast<double>(zoom_) * 100.0);
        const ImVec2 words = ImGui::CalcTextSize(zoom.c_str());
        list.AddText({low_.x + size_.x - words.x - ui::px(14.0F), low_.y + ui::px(10.0F)},
                     IM_COL32(150, 156, 170, 130), zoom.c_str());
    }
    for (const Node& node : editor.graph().nodes()) {
        if (is_comment(node)) {
            draw_comment(list, editor, node);
        }
    }
    draw_links(list, editor);
    for (const Node& node : editor.graph().nodes()) {
        if (!is_comment(node)) {
            const auto problem = problems.find(node.id);
            draw_node(list, editor, cache, node,
                      problem != problems.end() ? problem->second : std::string());
        }
    }
    if (doing_ == Doing::Selecting) {
        const ImVec2 start = to_screen(from_graph_);
        const ImVec2 now = ImGui::GetMousePos();
        list.AddRectFilled({std::min(start.x, now.x), std::min(start.y, now.y)},
                           {std::max(start.x, now.x), std::max(start.y, now.y)},
                           ui::packed(ui::faded(ui::colour::accent, 0.25F)));
        list.AddRect({std::min(start.x, now.x), std::min(start.y, now.y)},
                     {std::max(start.x, now.x), std::max(start.y, now.y)},
                     ui::packed(ui::colour::accent));
    }
    if (editor.graph().nodes().size() == 1) {
        const std::string hint = "Right click to add a node, or drag a picture in here";
        const ImVec2 space = ImGui::CalcTextSize(hint.c_str());
        list.AddText({low_.x + (size_.x - space.x) * 0.5F, low_.y + size_.y - space.y * 3.0F},
                     ui::packed(ui::colour::quiet), hint.c_str());
    }
    list.PopClipRect();

    // Says what a pin takes.
    if (hovered_pin_ && doing_ == Doing::Nothing && !ImGui::IsPopupOpen("add node")) {
        const Node& node = *editor.graph().find(hovered_pin_->node);
        const Pin& pin = hovered_pin_->input ? node.type->inputs[hovered_pin_->pin]
                                             : node.type->outputs[hovered_pin_->pin];
        const char* kind = pin.size == material::texture_size ? "a whole picture"
                           : pin.size == 0                    ? "numbers of any length"
                           : pin.size == 1                    ? "one number"
                           : pin.size == 2                    ? "two numbers"
                           : pin.size == 3                    ? "three numbers, such as a colour"
                                                              : "four numbers";
        ImGui::SetTooltip("%s%s%s\nDrag a line from here. Alt + click takes lines away",
                          std::string(pin.name).c_str(), pin.name.empty() ? "" : ": ", kind);
        if (hovered_pin_->input && !material::input_used(editor.graph(), node, hovered_pin_->pin)) {
            ImGui::SetTooltip("%s does nothing with the present settings.\nSee Blend mode and "
                              "Shading model in the details",
                              std::string(pin.name).c_str());
        }
    }
    draw_menu(editor);
}

} // namespace nf::editor
