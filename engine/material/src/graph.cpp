// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/graph.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace nf::material {

Node make_node(const NodeType& type, Vec2 place) {
    Node node;
    node.type = &type;
    node.place = place;
    for (const Pin& pin : type.inputs) {
        node.values.push_back(pin.start);
    }
    if (&type == &comment_type()) {
        node.text = "Comment";
        node.size = {260.0F, 160.0F};
    }
    return node;
}

bool input_used(const Graph& graph, const Node& node, std::size_t input) {
    const std::string_view key = node.type->inputs[input].key;
    if (node.type == &output_type()) {
        return output_pin(graph.settings, key).used;
    }
    return key != "mip" || node.mip != MipMode::Automatic;
}

Graph::Graph() {
    Node output = make_node(output_type(), {});
    output.id = next_++;
    nodes_.push_back(std::move(output));
}

const Node* Graph::find(NodeId id) const {
    const auto found = std::ranges::find(nodes_, id, &Node::id);
    return found == nodes_.end() ? nullptr : &*found;
}

Node* Graph::find(NodeId id) { return const_cast<Node*>(std::as_const(*this).find(id)); }

const Link* Graph::link_to(NodeId node, std::size_t input) const {
    const auto found = std::ranges::find_if(
        links_, [&](const Link& link) { return link.to == node && link.input == input; });
    return found == links_.end() ? nullptr : &*found;
}

NodeId Graph::add(const NodeType& type, Vec2 place) {
    NF_VERIFY(&type != &output_type(), "a material has only one output");
    Node node = make_node(type, place);
    node.id = next_++;
    nodes_.push_back(std::move(node));
    return nodes_.back().id;
}

Status Graph::add(Node node) {
    if (node.id == 0 || node.id == std::numeric_limits<NodeId>::max() || node.type == nullptr ||
        node.values.size() != node.type->inputs.size()) {
        return make_error(ErrorCode::InvalidArgument, "This is not a complete node");
    }
    if (node.type == &output_type()) {
        if (nodes_.size() > 1 || !links_.empty()) {
            return make_error(ErrorCode::InvalidArgument, "A material has only one output");
        }
        next_ = std::max(next_, node.id + 1);
        nodes_.front() = std::move(node);
        return {};
    }
    if (find(node.id) != nullptr) {
        return make_error(ErrorCode::InvalidArgument, "Two nodes have the number {}", node.id);
    }
    next_ = std::max(next_, node.id + 1);
    nodes_.push_back(std::move(node));
    return {};
}

bool Graph::depends_on(NodeId node, NodeId other) const {
    std::set<NodeId> seen;
    std::vector<NodeId> open{node};
    while (!open.empty()) {
        const NodeId now = open.back();
        open.pop_back();
        if (now == other) {
            return true;
        }
        if (!seen.insert(now).second) {
            continue;
        }
        for (const Link& link : links_) {
            if (link.to == now) {
                open.push_back(link.from);
            }
        }
    }
    return false;
}

Status Graph::connect(Link link) {
    const Node* from = find(link.from);
    const Node* to = find(link.to);
    if (from == nullptr || to == nullptr || link.output >= from->type->outputs.size() ||
        link.input >= to->type->inputs.size() || !to->type->inputs[link.input].linkable) {
        return make_error(ErrorCode::NotFound, "There is nothing to connect here");
    }
    if ((from->type->outputs[link.output].size == texture_size) !=
        (to->type->inputs[link.input].size == texture_size)) {
        return make_error(ErrorCode::InvalidArgument,
                          "\"Tex\" takes a whole picture, from a node such as Texture object");
    }
    if (depends_on(link.from, link.to)) {
        return make_error(ErrorCode::InvalidArgument, "This would go around in a circle");
    }
    disconnect(link.to, link.input);
    links_.push_back(link);
    return {};
}

void Graph::disconnect(NodeId node, std::size_t input) {
    std::erase_if(links_, [&](const Link& link) { return link.to == node && link.input == input; });
}

void Graph::remove(std::span<const NodeId> nodes) {
    const auto gone = [&](NodeId id) {
        return id != output().id && std::ranges::find(nodes, id) != nodes.end();
    };
    std::erase_if(links_, [&](const Link& link) { return gone(link.from) || gone(link.to); });
    std::erase_if(nodes_, [&](const Node& node) { return gone(node.id); });
}

std::vector<NodeId> Graph::duplicate(const Graph& from, std::span<const NodeId> nodes,
                                     Vec2 offset) {
    // A copy, since `from` may be this graph.
    std::vector<Node> chosen;
    for (const Node& node : from.nodes_) {
        if (node.type != &output_type() && std::ranges::find(nodes, node.id) != nodes.end()) {
            chosen.push_back(node);
        }
    }
    const std::vector<Link> links = from.links_;
    std::map<NodeId, NodeId> copies;
    std::vector<NodeId> made;
    for (Node& node : chosen) {
        const NodeId old = node.id;
        node.id = next_++;
        node.place = {node.place.x + offset.x, node.place.y + offset.y};
        copies[old] = node.id;
        made.push_back(node.id);
        nodes_.push_back(std::move(node));
    }
    for (const Link& link : links) {
        const auto source = copies.find(link.from);
        const auto target = copies.find(link.to);
        if (source != copies.end() && target != copies.end()) {
            links_.push_back({source->second, link.output, target->second, link.input});
        }
    }
    return made;
}

} // namespace nf::material
