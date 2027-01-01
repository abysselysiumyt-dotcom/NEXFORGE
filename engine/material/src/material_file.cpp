// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/material_file.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <limits>

namespace nf::material {
namespace {

using Json = nlohmann::json;

constexpr std::string_view format_name = "nexforge-material";
constexpr std::uintmax_t max_file_size = 16ULL * 1024 * 1024;
constexpr std::size_t max_nodes = 4096;

struct UseName {
    PictureUse use;
    std::string_view name;
};
constexpr std::array use_names{UseName{PictureUse::Colour, "colour"},
                               UseName{PictureUse::Numbers, "numbers"},
                               UseName{PictureUse::Normals, "normals"},
                               UseName{PictureUse::NormalsDirectX, "normals_directx"}};

template <typename T>
struct Name {
    T value;
    std::string_view name;
};
constexpr std::array blend_names{
    Name{Blend::Opaque, "opaque"},           Name{Blend::Masked, "masked"},
    Name{Blend::Translucent, "translucent"}, Name{Blend::Additive, "additive"},
    Name{Blend::Modulate, "modulate"},       Name{Blend::AlphaComposite, "alpha_composite"}};
constexpr std::array shading_names{Name{Shading::DefaultLit, "default_lit"},
                                   Name{Shading::Unlit, "unlit"},
                                   Name{Shading::Subsurface, "subsurface"},
                                   Name{Shading::Skin, "skin"},
                                   Name{Shading::ClearCoat, "clear_coat"},
                                   Name{Shading::Foliage, "foliage"},
                                   Name{Shading::Cloth, "cloth"},
                                   Name{Shading::Thin, "thin"}};
constexpr std::array refraction_names{
    Name{Refraction::None, "none"}, Name{Refraction::Index, "index"},
    Name{Refraction::Normal, "normal"}, Name{Refraction::Offset, "offset"}};
constexpr std::array wrap_names{Name{Wrap::Repeat, "repeat"}, Name{Wrap::Clamp, "clamp"},
                                Name{Wrap::Mirror, "mirror"}};
constexpr std::array mip_names{Name{MipMode::Automatic, "automatic"}, Name{MipMode::Level, "level"},
                               Name{MipMode::Bias, "bias"}};

template <typename Names, typename T>
std::string_view name_in(const Names& names, T value) {
    return std::ranges::find(names, value, &Name<T>::value)->name;
}

struct Flag {
    std::string_view name;
    bool Settings::*value;
};
constexpr std::array flags{Flag{"double_sided", &Settings::double_sided},
                           Flag{"dither_mask", &Settings::dither_mask},
                           Flag{"casts_shadow", &Settings::casts_shadow},
                           Flag{"fully_rough", &Settings::fully_rough},
                           Flag{"tangent_normals", &Settings::tangent_normals},
                           Flag{"depth_test", &Settings::depth_test},
                           Flag{"fog", &Settings::fog},
                           Flag{"wireframe", &Settings::wireframe}};

// --- Writing. Done by hand, because each node should stay on few lines, which makes changes
// --- easy to compare and merge.

std::string text_of(float number) {
    // JSON readers treat "-0" as the whole number 0, so do not write it.
    return number == 0.0F ? "0" : std::format("{}", number);
}
std::string text_of(Vec2 v) { return std::format("[{}, {}]", text_of(v.x), text_of(v.y)); }

std::string value_text(Vec4 v, int size) {
    if (size <= 1) {
        return text_of(v.x);
    }
    const std::array numbers{v.x, v.y, v.z, v.w};
    std::string text = "[";
    for (int i = 0; i < size; ++i) {
        text += (i > 0 ? ", " : "") + text_of(numbers.at(static_cast<std::size_t>(i)));
    }
    return text + "]";
}

std::string node_text(const Graph& graph, const Node& node) {
    std::string text = std::format("    {{\n      \"id\": {},\n      \"type\": \"{}\",\n"
                                   "      \"place\": {}",
                                   node.id, node.type->key, text_of(node.place));
    if (node.collapsed) {
        text += ",\n      \"collapsed\": true";
    }
    if (has_picture(*node.type)) {
        for (const UseName& entry : use_names) {
            if (entry.use == node.use) {
                text += std::format(",\n      \"use\": \"{}\"", entry.name);
            }
        }
        text += std::format(",\n      \"wrap\": \"{}\"", name_in(wrap_names, node.wrap));
        if (node.type == &picture_type()) {
            text += std::format(",\n      \"mip_mode\": \"{}\"", name_in(mip_names, node.mip));
        }
        if (node.picture) {
            text += std::format(",\n      \"picture\": \"{}\"", node.picture->to_string());
        }
    }
    if (node.type == &comment_type()) {
        text += std::format(",\n      \"text\": {},\n      \"size\": {}",
                            Json(node.text).dump(-1, ' ', false, Json::error_handler_t::replace),
                            text_of(node.size));
    }
    std::string inputs;
    for (std::size_t i = 0; i < node.type->inputs.size(); ++i) {
        const Pin& pin = node.type->inputs[i];
        std::string value;
        if (const Link* link = graph.link_to(node.id, i)) {
            const Node& from = *graph.find(link->from);
            value = std::format("{{ \"node\": {}, \"output\": \"{}\" }}", from.id,
                                from.type->outputs[link->output].key);
        } else if (pin.edit != Pin::Edit::None) {
            value = value_text(node.values[i], pin.size);
        } else {
            continue;
        }
        inputs += std::format("{}\n        \"{}\": {}", inputs.empty() ? "" : ",", pin.key, value);
    }
    if (!inputs.empty()) {
        text += ",\n      \"inputs\": {" + inputs + "\n      }";
    }
    return text + "\n    }";
}

// --- Reading. `where` is a path such as "nodes[3].inputs" for messages.

Error problem(const std::string& where, std::string_view what) {
    return make_error(ErrorCode::InvalidArgument, "{}: {}", where, what);
}

/// Unknown fields are errors: ignoring them would lose them on the next save.
Status check_fields(const Json& object, const std::string& where,
                    std::initializer_list<std::string_view> known) {
    if (!object.is_object()) {
        return problem(where, "should be an object");
    }
    for (const auto& [key, value] : object.items()) {
        if (std::ranges::find(known, std::string_view(key)) == known.end()) {
            return problem(where, std::format("has an unknown field \"{}\"", key));
        }
    }
    return {};
}

bool read_float(const Json& from, float& out) {
    // Also catches numbers that fit a double but not a float.
    return from.is_number() && std::isfinite(out = static_cast<float>(from.get<double>()));
}

Status read_numbers(const Json& from, const std::string& where, std::initializer_list<float*> out) {
    bool good = from.is_array() && from.size() == out.size();
    std::size_t i = 0;
    for (float* number : out) {
        good = good && read_float(from[i++], *number);
    }
    return good ? Status()
                : problem(where, std::format("should be a list of {} numbers", out.size()));
}

Status read_value(const Json& from, const std::string& where, int size, Vec4& out) {
    switch (size) {
    case 2:
        return read_numbers(from, where, {&out.x, &out.y});
    case 3:
        return read_numbers(from, where, {&out.x, &out.y, &out.z});
    case 4:
        return read_numbers(from, where, {&out.x, &out.y, &out.z, &out.w});
    default:
        if (!read_float(from, out.x)) {
            return problem(where, "should be a number");
        }
        out = {out.x, out.x, out.x, out.x};
        return {};
    }
}

std::optional<NodeId> read_node_id(const Json& object, const char* field) {
    const auto found = object.find(field);
    if (found == object.end() || !found->is_number_unsigned() || found->get<std::uint64_t>() == 0 ||
        found->get<std::uint64_t>() >= std::numeric_limits<NodeId>::max()) {
        return std::nullopt;
    }
    return found->get<NodeId>();
}

std::string text_at(const Json& object, const char* field) {
    const auto found = object.find(field);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A missing field leaves the value.
template <typename Names, typename T>
Status read_name(const Json& object, const char* field, const std::string& where,
                 const Names& names, T& out) {
    if (!object.contains(field)) {
        return {};
    }
    const std::string text = text_at(object, field);
    const auto known = std::ranges::find(names, std::string_view(text), &Name<T>::name);
    if (known == names.end()) {
        std::string all;
        for (const auto& entry : names) {
            all += (all.empty() ? "" : ", ") + std::string(entry.name);
        }
        return problem(where + "." + field, "should be one of: " + all);
    }
    out = known->value;
    return {};
}

Status read_settings(const Json& object, Settings& out) {
    NF_RETURN_IF_ERROR(check_fields(object, "settings",
                                    {"blend", "shading", "refraction", "mask_clip", "double_sided",
                                     "dither_mask", "casts_shadow", "fully_rough",
                                     "tangent_normals", "depth_test", "fog", "wireframe"}));
    NF_RETURN_IF_ERROR(read_name(object, "blend", "settings", blend_names, out.blend));
    NF_RETURN_IF_ERROR(read_name(object, "shading", "settings", shading_names, out.shading));
    NF_RETURN_IF_ERROR(
        read_name(object, "refraction", "settings", refraction_names, out.refraction));
    if (object.contains("mask_clip") && !read_float(object["mask_clip"], out.mask_clip)) {
        return problem("settings.mask_clip", "should be a number");
    }
    for (const Flag& flag : flags) {
        if (const auto found = object.find(flag.name); found != object.end()) {
            if (!found->is_boolean()) {
                return problem("settings." + std::string(flag.name), "should be true or false");
            }
            out.*flag.value = found->get<bool>();
        }
    }
    return {};
}

Status read_picture(const Json& object, const std::string& where, Node& node) {
    NF_RETURN_IF_ERROR(read_name(object, "wrap", where, wrap_names, node.wrap));
    NF_RETURN_IF_ERROR(read_name(object, "mip_mode", where, mip_names, node.mip));
    const std::string use = text_at(object, "use");
    const auto known = std::ranges::find(use_names, use, &UseName::name);
    if (known == use_names.end()) {
        return problem(where + ".use",
                       R"(should be "colour", "numbers", "normals" or "normals_directx")");
    }
    node.use = known->use;
    if (object.contains("picture")) {
        node.picture = AssetId::parse(text_at(object, "picture"));
        if (!node.picture) {
            return problem(where + ".picture", "should be an ID of 32 hexadecimal digits");
        }
    }
    return {};
}

Result<Node> read_node(const Json& object, const std::string& where) {
    NF_RETURN_IF_ERROR(check_fields(object, where,
                                    {"id", "type", "place", "inputs", "use", "picture", "text",
                                     "size", "wrap", "mip_mode", "collapsed"}));
    const auto id = read_node_id(object, "id");
    if (!id) {
        return problem(where + ".id", "should be a whole number from 1");
    }
    const NodeType* type = find_type(text_at(object, "type"));
    if (type == nullptr) {
        return problem(where + ".type", "is not a kind of node that this version knows");
    }
    Node node = make_node(*type, {});
    node.id = *id;
    if (object.contains("place")) {
        NF_RETURN_IF_ERROR(
            read_numbers(object["place"], where + ".place", {&node.place.x, &node.place.y}));
    }
    if (const auto collapsed = object.find("collapsed"); collapsed != object.end()) {
        if (!collapsed->is_boolean()) {
            return problem(where + ".collapsed", "should be true or false");
        }
        node.collapsed = collapsed->get<bool>();
    }
    if (has_picture(*type)) {
        NF_RETURN_IF_ERROR(read_picture(object, where, node));
    } else if (object.contains("use") || object.contains("picture") || object.contains("wrap") ||
               object.contains("mip_mode")) {
        return problem(where, "this type of node cannot have a picture");
    }
    if (type == &comment_type()) {
        node.text = text_at(object, "text");
        if (object.contains("size")) {
            NF_RETURN_IF_ERROR(
                read_numbers(object["size"], where + ".size", {&node.size.x, &node.size.y}));
        }
    } else if (object.contains("text") || object.contains("size")) {
        return problem(where, "only a node of type \"comment\" can have a text");
    }
    return node;
}

/// Everything that is connected or has a number. All nodes must be there already.
Status read_inputs(const Json& object, const std::string& where, Graph& graph, NodeId id,
                   int version) {
    const auto inputs = object.find("inputs");
    if (inputs == object.end()) {
        return {};
    }
    if (!inputs->is_object()) {
        return problem(where + ".inputs", "should be an object");
    }
    for (const auto& [key, value] : inputs->items()) {
        const std::string at = std::format("{}.inputs.{}", where, key);
        const NodeType& type = *graph.find(id)->type;
        // In version 1, this was the name of the mask.
        const bool renamed = version == 1 && &type == &output_type() && key == "opacity";
        const auto pin = find_pin(type.inputs, renamed ? "opacity_mask" : std::string_view(key));
        if (!pin) {
            return problem(at, std::format("A node of type \"{}\" has no such input", type.key));
        }
        if (!value.is_object()) {
            if (type.inputs[*pin].edit == Pin::Edit::None) {
                return problem(at, "can only be connected, and has no number");
            }
            NF_RETURN_IF_ERROR(
                read_value(value, at, type.inputs[*pin].size, graph.find(id)->values[*pin]));
            continue;
        }
        NF_RETURN_IF_ERROR(check_fields(value, at, {"node", "output"}));
        const auto from = read_node_id(value, "node");
        const Node* source = from ? graph.find(*from) : nullptr;
        if (source == nullptr) {
            return problem(at, "is connected to a node that does not exist");
        }
        const auto output = find_pin(source->type->outputs, text_at(value, "output"));
        if (!output) {
            return problem(at, "is connected to an output that does not exist");
        }
        if (const Status connected = graph.connect({*from, *output, id, *pin}); !connected) {
            return problem(at, connected.error().message);
        }
    }
    return {};
}

} // namespace

std::string write_material(const Graph& graph) {
    const Settings& settings = graph.settings;
    std::string text = std::format(
        "{{\n  \"format\": \"{}\",\n  \"version\": {},\n  \"settings\": {{\n"
        "    \"blend\": \"{}\",\n    \"shading\": \"{}\",\n    \"refraction\": \"{}\",\n"
        "    \"mask_clip\": {}",
        format_name, material_format_version, name_in(blend_names, settings.blend),
        name_in(shading_names, settings.shading), name_in(refraction_names, settings.refraction),
        text_of(settings.mask_clip));
    for (const Flag& flag : flags) {
        text += std::format(",\n    \"{}\": {}", flag.name, settings.*flag.value);
    }
    text += "\n  },\n  \"nodes\": [";
    bool first = true;
    for (const Node& node : graph.nodes()) {
        text += (first ? "\n" : ",\n") + node_text(graph, node);
        first = false;
    }
    return text + "\n  ]\n}\n";
}

Result<Graph> read_material(std::string_view text) {
    // Strict: broken text gives a discarded value instead of an exception.
    const Json root = Json::parse(text, nullptr, false);
    if (!root.is_object() || text_at(root, "format") != format_name) {
        return problem("material", "This is not a NEXFORGE material, or it is damaged");
    }
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_unsigned() || *version == 0U) {
        return problem("version", "should be a positive whole number");
    }
    if (*version > static_cast<unsigned>(material_format_version)) {
        return problem("version", "It was made with a newer version of NEXFORGE");
    }
    NF_RETURN_IF_ERROR(
        check_fields(root, "material", {"format", "version", "double_sided", "settings", "nodes"}));
    const int age = version->get<int>();
    Graph graph;
    if (const auto settings = root.find("settings"); settings != root.end()) {
        NF_RETURN_IF_ERROR(read_settings(*settings, graph.settings));
    }
    if (const auto both = root.find("double_sided"); both != root.end()) {
        if (!both->is_boolean()) {
            return problem("double_sided", "should be true or false");
        }
        graph.settings.double_sided = both->get<bool>();
    }
    const auto nodes = root.find("nodes");
    if (nodes == root.end() || !nodes->is_array() || nodes->empty()) {
        return problem("nodes", "should be a list of nodes");
    }
    if (nodes->size() > max_nodes) {
        return problem("nodes", std::format("should not be more than {}", max_nodes));
    }
    std::vector<NodeId> ids;
    for (std::size_t i = 0; i < nodes->size(); ++i) {
        const std::string where = std::format("nodes[{}]", i);
        auto node = read_node((*nodes)[i], where);
        if (!node) {
            return node.error();
        }
        // Everything else counts on the output being there.
        if ((i == 0) != (node.value().type == &output_type())) {
            return problem(where, "The first node, and only that one, should be the output");
        }
        ids.push_back(node.value().id);
        if (const Status added = graph.add(std::move(node).value()); !added) {
            return problem(where, added.error().message);
        }
    }
    for (std::size_t i = 0; i < nodes->size(); ++i) {
        NF_RETURN_IF_ERROR(
            read_inputs((*nodes)[i], std::format("nodes[{}]", i), graph, ids[i], age));
    }
    if (age == 1) { // It had holes wherever its opacity was below a half.
        const std::size_t mask = *find_pin(output_type().inputs, "opacity_mask");
        graph.settings.mask_clip = 0.5F;
        if (graph.link_to(graph.output().id, mask) != nullptr ||
            graph.output().values[mask].x < 1.0F) {
            graph.settings.blend = Blend::Masked;
        }
    }
    return graph;
}

Status save_material(const Graph& graph, const std::filesystem::path& path) {
    return write_file_atomic(path, write_material(graph));
}

Result<Graph> load_material(const std::filesystem::path& path) {
    const auto text = read_file(path, max_file_size);
    if (!text) {
        return text.error();
    }
    auto graph = read_material(text.value());
    if (!graph) {
        return make_error(graph.error().code, "{}: {}", display_path(path.filename()),
                          graph.error().message);
    }
    return graph;
}

} // namespace nf::material
