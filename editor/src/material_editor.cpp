// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/material_editor.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>

namespace nf::editor {
namespace {

using material::Graph;
using material::Link;
using material::Node;
using material::NodeId;
using material::NodeType;
using material::PictureUse;

constexpr std::size_t most_steps = 200;

Vec2 add(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }

/// The pin of `type` that something new should be connected to.
std::optional<std::size_t> first_fitting(const NodeType& type, bool input) {
    const auto& pins = input ? type.inputs : type.outputs;
    const auto found = std::ranges::find(pins, true, &material::Pin::linkable);
    return found == pins.end() ? std::nullopt
                               : std::optional(static_cast<std::size_t>(found - pins.begin()));
}

/// A colour picture is rarely meant as a normal or as a roughness.
void adapt_picture(Graph& graph, const Link& link) {
    Node& from = *graph.find(link.from);
    if (from.type != &material::picture_type() || from.use != PictureUse::Colour) {
        return;
    }
    const auto used_elsewhere = std::ranges::count(graph.links(), link.from, &Link::from) > 1;
    const Node& to = *graph.find(link.to);
    if (used_elsewhere) {
        return;
    }
    const std::string_view key = to.type->inputs[link.input].key;
    const bool end = to.type == &material::output_type();
    if (key == "normal") {
        from.use = PictureUse::Normals;
    } else if (end &&
               (key == "roughness" || key == "metallic" || key == "occlusion" ||
                key == "specular" || key == "opacity" || key == "opacity_mask") &&
               link.output != 4) {
        // Alpha has the same numbers either way, and the colours are probably needed, too.
        from.use = PictureUse::Numbers;
    }
}

/// For a comment around these.
NodeRect frame_around(const Graph& graph, const std::set<NodeId>& nodes) {
    constexpr float far = std::numeric_limits<float>::max();
    NodeRect all{{far, far}, {-far, -far}};
    for (const NodeId id : nodes) {
        const NodeRect own = rect_of(graph, *graph.find(id));
        all.low = {std::min(all.low.x, own.low.x), std::min(all.low.y, own.low.y)};
        all.high = {std::max(all.high.x, own.high.x), std::max(all.high.y, own.high.y)};
    }
    constexpr float edge = 16.0F;
    return {{all.low.x - edge, all.low.y - edge - node_title_height},
            {all.high.x + edge, all.high.y + edge}};
}

} // namespace

bool is_compact(const Node& node) {
    static const NodeType* number = material::find_type("number");
    return node.type == number;
}

bool pin_visible(const Graph& graph, const Node& node, bool input, std::size_t pin) {
    if (is_compact(node)) {
        return !input;
    }
    if (!node.collapsed) {
        return true;
    }
    if (input) {
        return graph.link_to(node.id, pin) != nullptr;
    }
    return pin == 0 || std::ranges::any_of(graph.links(), [&](const Link& link) {
               return link.from == node.id && link.output == pin;
           });
}

namespace {

std::size_t visible_pins(const Graph& graph, const Node& node, bool input, std::size_t before) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < before; ++i) {
        count += pin_visible(graph, node, input, i) ? 1U : 0U;
    }
    return count;
}

float width_of(const Node& node) {
    return is_compact(node) ? 84.0F : node.type == &material::output_type() ? 226.0F : node_width;
}

constexpr float picture_size = 100.0F;

} // namespace

std::optional<NodeRect> thumbnail_of(const Graph& graph, const Node& node) {
    if (!material::has_picture(*node.type) || node.collapsed) {
        return std::nullopt;
    }
    const std::size_t rows = visible_pins(graph, node, true, node.type->inputs.size());
    const Vec2 low = add(
        node.place, {12.0F, node_title_height + 6.0F + node_row_height * static_cast<float>(rows)});
    return NodeRect{low, add(low, {picture_size, picture_size})};
}

NodeRect rect_of(const Graph& graph, const Node& node) {
    if (node.type == &material::comment_type()) {
        return {node.place, add(node.place, node.size)};
    }
    const std::size_t rows =
        std::max({visible_pins(graph, node, true, node.type->inputs.size()),
                  visible_pins(graph, node, false, node.type->outputs.size()), std::size_t{1}});
    float height = node_title_height + node_row_height * static_cast<float>(rows) + 8.0F;
    if (const auto picture = thumbnail_of(graph, node)) {
        height = std::max(height, picture->high.y - node.place.y + 10.0F);
    }
    return {node.place, add(node.place, {width_of(node), height})};
}

Vec2 pin_place(const Graph& graph, const Node& node, bool input, std::size_t pin) {
    const float x = input ? 12.0F : width_of(node) - 12.0F;
    if (!pin_visible(graph, node, input, pin)) {
        return add(node.place, {x, node_title_height * 0.5F});
    }
    const auto row = static_cast<float>(visible_pins(graph, node, input, pin));
    return add(node.place, {x, node_title_height + 4.0F + node_row_height * (row + 0.5F)});
}

PictureUse guess_use(const std::string& file_name) {
    std::string name;
    for (const char c : file_name.substr(0, file_name.rfind('.'))) {
        name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const auto has = [&](std::initializer_list<std::string_view> words) {
        return std::ranges::any_of(words, [&](std::string_view word) {
            // Short ones only as the last part, or "portrait" would be a roughness.
            return word.starts_with('_') ? name.ends_with(word)
                                         : name.find(word) != std::string::npos;
        });
    };
    if (has({"normal_dx", "normaldx", "normal_directx", "nor_dx"})) {
        return PictureUse::NormalsDirectX;
    }
    if (has({"normal", "_nrm", "_nor", "_n", "nor_gl"})) {
        return PictureUse::Normals;
    }
    if (has({"rough", "metal", "occlusion", "height", "displace", "opacity", "mask", "gloss", "_ao",
             "_arm", "_orm", "_r", "_m", "_h", "_disp"})) {
        return PictureUse::Numbers;
    }
    return PictureUse::Colour;
}

void MaterialEditor::changed() {
    ++revision_;
    std::erase_if(selection_, [this](NodeId id) { return graph_.find(id) == nullptr; });
}

void MaterialEditor::change(const std::string& label, const std::function<void(Graph&)>& what) {
    Graph before = graph_;
    what(graph_);
    if (graph_ == before) {
        return;
    }
    if (label != label_ || gesture_ != last_gesture_ || undo_.empty()) {
        undo_.push_back(std::move(before));
        if (undo_.size() > most_steps) {
            undo_.erase(undo_.begin());
        }
    }
    label_ = label;
    last_gesture_ = gesture_;
    redo_.clear();
    changed();
}

void MaterialEditor::replace(Graph graph) {
    end_gesture();
    change("Load", [&](Graph& target) { target = std::move(graph); });
    end_gesture();
}

void MaterialEditor::undo() {
    if (can_undo()) {
        redo_.push_back(std::exchange(graph_, std::move(undo_.back())));
        undo_.pop_back();
        end_gesture();
        changed();
    }
}

void MaterialEditor::redo() {
    if (can_redo()) {
        undo_.push_back(std::exchange(graph_, std::move(redo_.back())));
        redo_.pop_back();
        end_gesture();
        changed();
    }
}

void MaterialEditor::select_all() {
    selection_.clear();
    for (const Node& node : graph_.nodes()) {
        selection_.insert(node.id);
    }
}

std::set<NodeId> MaterialEditor::nodes_in(const NodeRect& rect) const {
    std::set<NodeId> found;
    for (const Node& node : graph_.nodes()) {
        const NodeRect own = rect_of(graph_, node);
        if (node.type == &material::comment_type()
                ? rect.contains(own.low) && rect.contains(own.high)
                : rect.touches(own)) {
            found.insert(node.id);
        }
    }
    return found;
}

NodeId MaterialEditor::add(const NodeType& type, Vec2 place, const std::optional<OpenEnd>& to) {
    NodeId made = 0;
    end_gesture();
    change("Add " + std::string(type.name), [&](Graph& graph) {
        made = graph.add(type, place);
        if (!to) {
            return;
        }
        const auto pin = first_fitting(type, !to->input);
        if (!pin) {
            return;
        }
        const Link link =
            to->input ? Link{made, *pin, to->node, to->pin} : Link{to->node, to->pin, made, *pin};
        // The line should go straight into the new node.
        Node& node = *graph.find(made);
        const Vec2 dot = pin_place(graph, node, !to->input, *pin);
        node.place = {node.place.x - (dot.x - place.x), node.place.y - (dot.y - place.y)};
        if (graph.connect(link)) {
            adapt_picture(graph, link);
        }
    });
    end_gesture();
    selection_ = {made};
    return made;
}

NodeId MaterialEditor::add_picture(AssetId picture, const std::string& file_name, Vec2 place) {
    NodeId made = 0;
    end_gesture();
    change("Add picture", [&](Graph& graph) {
        made = graph.add(material::picture_type(), place);
        graph.find(made)->picture = picture;
        graph.find(made)->use = guess_use(file_name);
    });
    end_gesture();
    selection_ = {made};
    return made;
}

NodeId MaterialEditor::add_comment(Vec2 place) {
    Vec2 size{260.0F, 160.0F};
    if (!selection_.empty()) {
        const NodeRect frame = frame_around(graph_, selection_);
        place = frame.low;
        size = {frame.high.x - frame.low.x, frame.high.y - frame.low.y};
    }
    NodeId made = 0;
    end_gesture();
    change("Add comment", [&](Graph& graph) {
        made = graph.add(material::comment_type(), place);
        graph.find(made)->size = size;
    });
    end_gesture();
    selection_ = {made};
    return made;
}

Status MaterialEditor::connect(Link link) {
    Status status;
    end_gesture();
    change("Connect", [&](Graph& graph) {
        status = graph.connect(link);
        if (status) {
            adapt_picture(graph, link);
        }
    });
    end_gesture();
    return status;
}

void MaterialEditor::move_selected(Vec2 way) {
    if (moving_gesture_ != gesture_) {
        moving_gesture_ = gesture_;
        moving_ = selection_;
        for (const NodeId id : selection_) {
            const Node& node = *graph_.find(id);
            if (node.type == &material::comment_type()) {
                const NodeRect frame = rect_of(graph_, node);
                for (const Node& other : graph_.nodes()) {
                    const NodeRect own = rect_of(graph_, other);
                    if (frame.contains(own.low) && frame.contains(own.high)) {
                        moving_.insert(other.id);
                    }
                }
            }
        }
    }
    change("Move", [&](Graph& graph) {
        for (const NodeId id : moving_) {
            if (Node* node = graph.find(id)) {
                node->place = ::nf::editor::add(node->place, way);
            }
        }
    });
}

void MaterialEditor::arrange() {
    // Each comment stays around the nodes that it had.
    std::map<NodeId, std::set<NodeId>> framed;
    for (const Node& node : graph_.nodes()) {
        if (node.type == &material::comment_type()) {
            std::set<NodeId> inside = nodes_in(rect_of(graph_, node));
            std::erase_if(inside, [&](NodeId id) {
                const NodeRect own = rect_of(graph_, *graph_.find(id));
                return graph_.find(id)->type == &material::comment_type() ||
                       !rect_of(graph_, node).contains(own.low) ||
                       !rect_of(graph_, node).contains(own.high);
            });
            framed[node.id] = std::move(inside);
        }
    }
    // The longest way to the output says in which column a node is.
    std::map<NodeId, std::size_t> columns{{graph_.output().id, 0}};
    for (bool again = true; again;) { // Ends, since there are no circles.
        again = false;
        for (const Link& link : graph_.links()) {
            const auto to = columns.find(link.to);
            if (to == columns.end()) {
                continue;
            }
            std::size_t& from = columns.try_emplace(link.from, 0).first->second;
            if (from <= to->second) {
                from = to->second + 1;
                again = true;
            }
        }
    }
    std::vector<std::vector<NodeId>> order;
    for (const auto& [id, column] : columns) {
        order.resize(std::max(order.size(), column + 1));
        order[column].push_back(id);
    }
    constexpr float between_columns = 64.0F;
    constexpr float between_rows = 20.0F;
    end_gesture();
    change("Arrange", [&](Graph& graph) {
        Node& output = *graph.find(graph.output().id);
        for (std::size_t column = 1; column < order.size(); ++column) {
            // Where a node would be if its line went straight to the first pin that it goes to.
            std::vector<std::pair<float, NodeId>> wanted;
            for (const NodeId id : order[column]) {
                float sum = 0.0F;
                float count = 0.0F;
                for (const Link& link : graph.links()) {
                    if (link.from == id && columns.contains(link.to)) {
                        const Node& node = *graph.find(id);
                        sum += pin_place(graph, *graph.find(link.to), true, link.input).y -
                               (pin_place(graph, node, false, link.output).y - node.place.y);
                        count += 1.0F;
                    }
                }
                // Whole numbers, so that arranging again changes nothing.
                wanted.emplace_back(std::round(sum / std::max(count, 1.0F)), id);
            }
            std::ranges::sort(wanted);
            float free = -std::numeric_limits<float>::max();
            float moved = 0.0F;
            for (const auto& [y, id] : wanted) {
                Node& node = *graph.find(id);
                const float height = rect_of(graph, node).high.y - rect_of(graph, node).low.y;
                node.place = {output.place.x -
                                  static_cast<float>(column) * (node_width + between_columns),
                              std::max(y, free)};
                moved += node.place.y - y;
                free = node.place.y + height + between_rows;
            }
            // They were only pushed down, so the middle has to go back up.
            for (const auto& [y, id] : wanted) {
                graph.find(id)->place.y -= std::round(moved / static_cast<float>(wanted.size()));
            }
        }
        for (const auto& [comment, inside] : framed) {
            if (!inside.empty()) {
                const NodeRect frame = frame_around(graph, inside);
                graph.find(comment)->place = frame.low;
                graph.find(comment)->size = {frame.high.x - frame.low.x,
                                             frame.high.y - frame.low.y};
            }
        }
    });
    end_gesture();
}

void MaterialEditor::delete_selected() {
    const std::vector<NodeId> nodes(selection_.begin(), selection_.end());
    end_gesture();
    change("Delete", [&](Graph& graph) { graph.remove(nodes); });
    end_gesture();
}

bool MaterialEditor::can_copy() const {
    return std::ranges::any_of(selection_, [this](NodeId id) { return id != graph_.output().id; });
}

Graph MaterialEditor::copy() const {
    Graph copied;
    const std::vector<NodeId> nodes(selection_.begin(), selection_.end());
    (void)copied.duplicate(graph_, nodes, {});
    return copied;
}

void MaterialEditor::paste(const Graph& from, Vec2 place) {
    std::vector<NodeId> nodes;
    constexpr float far = std::numeric_limits<float>::max();
    Vec2 corner{far, far};
    for (const Node& node : from.nodes()) {
        if (node.id != from.output().id) {
            nodes.push_back(node.id);
            corner = {std::min(corner.x, node.place.x), std::min(corner.y, node.place.y)};
        }
    }
    if (nodes.empty()) {
        return;
    }
    std::vector<NodeId> made;
    end_gesture();
    change("Paste", [&](Graph& graph) {
        made = graph.duplicate(from, nodes, {place.x - corner.x, place.y - corner.y});
    });
    end_gesture();
    selection_ = {made.begin(), made.end()};
}

void MaterialEditor::duplicate_selected() {
    if (!can_copy()) {
        return;
    }
    const std::vector<NodeId> nodes(selection_.begin(), selection_.end());
    std::vector<NodeId> made;
    end_gesture();
    change("Duplicate",
           [&](Graph& graph) { made = graph.duplicate(graph, nodes, {32.0F, 32.0F}); });
    end_gesture();
    selection_ = {made.begin(), made.end()};
}

} // namespace nf::editor
