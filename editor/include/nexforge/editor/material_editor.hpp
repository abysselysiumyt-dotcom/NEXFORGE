// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/material/graph.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace nf::editor {

// --- Where the parts of a node are, in pixels at a zoom of 100%.

inline constexpr float node_title_height = 26.0F;
inline constexpr float node_row_height = 22.0F;
inline constexpr float node_width = 184.0F;

struct NodeRect {
    Vec2 low;
    Vec2 high;
    [[nodiscard]] bool contains(Vec2 p) const {
        return p.x >= low.x && p.x <= high.x && p.y >= low.y && p.y <= high.y;
    }
    [[nodiscard]] bool touches(const NodeRect& other) const {
        return low.x <= other.high.x && other.low.x <= high.x && low.y <= other.high.y &&
               other.low.y <= high.y;
    }
};
[[nodiscard]] NodeRect rect_of(const material::Graph& graph, const material::Node& node);
/// A collapsed node only shows what is connected, and a single number shows it in its title.
[[nodiscard]] bool pin_visible(const material::Graph& graph, const material::Node& node, bool input,
                               std::size_t pin);
/// The middle of the dot of a pin. In the title if it is not visible.
[[nodiscard]] Vec2 pin_place(const material::Graph& graph, const material::Node& node, bool input,
                             std::size_t pin);
/// Where the picture of a node is shown. Nothing if it has none.
[[nodiscard]] std::optional<NodeRect> thumbnail_of(const material::Graph& graph,
                                                   const material::Node& node);
/// Whether it is shown as one small number.
[[nodiscard]] bool is_compact(const material::Node& node);

/// A material that somebody is working on: the graph with undo, and what is selected.
class MaterialEditor {
  public:
    explicit MaterialEditor(material::Graph graph) : graph_(std::move(graph)) {}

    [[nodiscard]] const material::Graph& graph() const { return graph_; }
    /// Another number whenever the graph changes.
    [[nodiscard]] std::uint64_t revision() const { return revision_; }

    /// Changes the graph as one step for undo. Steps with the same label belong together until
    /// end_gesture(), for example while something is dragged.
    void change(const std::string& label, const std::function<void(material::Graph&)>& what);
    void end_gesture() { ++gesture_; }
    [[nodiscard]] bool can_undo() const { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const { return !redo_.empty(); }
    void undo();
    void redo();
    /// The file was changed by something else. Can be undone.
    void replace(material::Graph graph);

    [[nodiscard]] const std::set<material::NodeId>& selection() const { return selection_; }
    [[nodiscard]] bool selected(material::NodeId id) const { return selection_.contains(id); }
    void select(std::set<material::NodeId> nodes) { selection_ = std::move(nodes); }
    void select_all();
    /// The nodes that touch a rectangle. Comments only count if they are wholly inside.
    [[nodiscard]] std::set<material::NodeId> nodes_in(const NodeRect& rect) const;

    /// Adds a node and selects it. `to` is a pin that was dragged into the empty space, and gets
    /// connected to the first pin that fits.
    struct OpenEnd {
        material::NodeId node = 0;
        std::size_t pin = 0;
        bool input = false; ///< It is an input, so it needs an output.
    };
    material::NodeId add(const material::NodeType& type, Vec2 place,
                         const std::optional<OpenEnd>& to = std::nullopt);
    material::NodeId add_picture(AssetId picture, const std::string& file_name, Vec2 place);
    /// A frame around what is selected, or at a place.
    material::NodeId add_comment(Vec2 place);
    [[nodiscard]] Status connect(material::Link link);
    /// Moves everything that is selected. Comments take along what was inside of them when the
    /// gesture began.
    void move_selected(Vec2 way);

    /// Places all nodes in columns from left to right, so that lines cross little.
    void arrange();

    void delete_selected();
    void duplicate_selected();
    [[nodiscard]] bool can_copy() const;
    /// The selected nodes, for paste(), also into another material.
    [[nodiscard]] material::Graph copy() const;
    void paste(const material::Graph& nodes, Vec2 place);

  private:
    void changed();

    material::Graph graph_;
    std::uint64_t revision_ = 1;
    std::set<material::NodeId> selection_;
    std::vector<material::Graph> undo_;
    std::vector<material::Graph> redo_;
    std::string label_;
    std::uint64_t gesture_ = 1;
    std::uint64_t last_gesture_ = 0;
    std::uint64_t moving_gesture_ = 0;
    std::set<material::NodeId> moving_; ///< What moves along in that gesture.
};

/// What a picture is for, judged by its name: "rock_normal.png" is a normal map.
[[nodiscard]] material::PictureUse guess_use(const std::string& file_name);

} // namespace nf::editor
