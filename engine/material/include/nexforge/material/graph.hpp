// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/core/unique_id.hpp"
#include "nexforge/material/node_types.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace nf::material {

/// What the numbers in a picture mean.
enum class PictureUse {
    Colour,        ///< As one sees it.
    Numbers,       ///< Such as roughness. Used as they are.
    Normals,       ///< A normal map with Y up, as from Blender.
    NormalsDirectX ///< A normal map with Y down, as from Unreal.
};

using NodeId = std::uint32_t;

struct Node {
    NodeId id = 0; ///< Unique in its graph. Never 0.
    const NodeType* type = nullptr;
    Vec2 place;               ///< Its top left corner in the editor.
    std::vector<Vec4> values; ///< For each input. Used while nothing is connected.
    // --- Only for the type "picture".
    std::optional<AssetId> picture = {};
    PictureUse use = PictureUse::Colour;
    // --- Only for the type "comment".
    std::string text = {};
    Vec2 size = {};

    friend bool operator==(const Node&, const Node&) = default;
};

struct Link {
    NodeId from = 0;
    std::size_t output = 0;
    NodeId to = 0;
    std::size_t input = 0;

    friend bool operator==(const Link&, const Link&) = default;
};

/// Nodes and how they are connected. Always has exactly one output node, no circles, and at
/// most one link to each input.
class Graph {
  public:
    /// Only has the output node.
    Graph();

    [[nodiscard]] const std::vector<Node>& nodes() const { return nodes_; }
    [[nodiscard]] const std::vector<Link>& links() const { return links_; }
    [[nodiscard]] const Node* find(NodeId id) const;
    /// To change its numbers, place, picture or text. Leave its ID, its type and how many
    /// numbers it has.
    [[nodiscard]] Node* find(NodeId id);
    [[nodiscard]] const Node& output() const { return nodes_.front(); }
    /// What is connected to an input.
    [[nodiscard]] const Link* link_to(NodeId node, std::size_t input) const;

    /// Anything but another output.
    NodeId add(const NodeType& type, Vec2 place);
    /// The same with a given ID, for reading files. Fails if it is taken.
    [[nodiscard]] Status add(Node node);
    /// Replaces what was connected to the input.
    [[nodiscard]] Status connect(Link link);
    void disconnect(NodeId node, std::size_t input);
    /// With their links. The output stays.
    void remove(std::span<const NodeId> nodes);
    /// Adds copies with the links between them. Returns the new ones.
    std::vector<NodeId> duplicate(const Graph& from, std::span<const NodeId> nodes, Vec2 offset);

    /// Whether `node` uses `other`, directly or through others.
    [[nodiscard]] bool depends_on(NodeId node, NodeId other) const;

    bool double_sided = false; ///< Surfaces are also seen from behind.

    friend bool operator==(const Graph&, const Graph&) = default;

  private:
    std::vector<Node> nodes_; ///< The output is always the first one.
    std::vector<Link> links_;
    NodeId next_ = 1;
};

/// A node with the numbers it starts with.
[[nodiscard]] Node make_node(const NodeType& type, Vec2 place);

} // namespace nf::material
