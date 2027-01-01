// SPDX-License-Identifier: Apache-2.0
#include "nexforge/material/program.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>

namespace nf::material {
namespace {

constexpr std::array<std::string_view, 5> type_names{"", "float", "vec2", "vec3", "vec4"};

std::string_view glsl_type(int size) { return type_names.at(static_cast<std::size_t>(size)); }

/// Something that can be used in GLSL.
struct Expression {
    std::string code;
    int size = 1;
};

/// Makes it longer or shorter. One number becomes as many equal ones. Otherwise what is missing
/// is 0, and what is too much is left out.
std::string converted(const Expression& from, int size) {
    if (from.size == size) {
        return from.code;
    }
    if (from.size == 1) {
        return std::format("{}({})", glsl_type(size), from.code);
    }
    if (from.size > size) {
        return std::format("({}).{}", from.code,
                           std::string_view("xyzw").substr(0, static_cast<std::size_t>(size)));
    }
    return std::format("{}({}{})", glsl_type(size), from.code,
                       size - from.size == 2 ? ", 0.0, 0.0" : ", 0.0");
}

std::string replaced(std::string_view text, std::string_view what, std::string_view with) {
    std::string result;
    for (std::size_t at = 0; at < text.size();) {
        if (text.substr(at).starts_with(what)) {
            result += with;
            at += what.size();
        } else {
            result += text[at++];
        }
    }
    return result;
}

class Writer {
  public:
    explicit Writer(const Graph& graph) : graph_(graph) {}

    Program write() {
        const Node& output = graph_.output();
        const Settings& settings = graph_.settings;
        // What moves the surface is calculated for its points, and everything else for pixels.
        std::vector<std::size_t> surface;
        std::size_t offset = 0;
        for (std::size_t i = 0; i < output.type->inputs.size(); ++i) {
            if (output.type->inputs[i].key == "offset") {
                offset = i;
            } else if (input_used(graph_, output, i)) {
                surface.push_back(i);
            }
        }
        std::string functions;
        const Vec4 still = output.values[offset];
        program_.offset = graph_.link_to(output.id, offset) != nullptr || still.x != 0.0F ||
                          still.y != 0.0F || still.z != 0.0F;
        if (program_.offset) {
            const std::string result = write_inputs({offset})[0];
            functions += "\nvec3 material_offset() {\n" + body_ + "    return " + result + ";\n}\n";
        }
        const std::vector<std::string> inputs = write_inputs(surface);
        for (std::size_t i = 0; i < surface.size(); ++i) {
            set_surface(output.type->inputs[surface[i]].key, inputs[i]);
        }
        functions += "\nvoid material(inout Surface surface) {\n" + body_ + "}\n";

        const auto define = [this](std::string_view name, int value = 1) {
            defines_ += std::format("#define {} {}\n", name, value);
        };
        if (settings.shading != Shading::DefaultLit) {
            define("SHADING_MODEL", static_cast<int>(settings.shading));
        }
        if (settings.blend != Blend::Opaque) {
            define("BLEND_MODE", static_cast<int>(settings.blend));
        }
        const auto matters = [&](std::string_view key) {
            const std::size_t i = *find_pin(output.type->inputs, key);
            return input_used(graph_, output, i) &&
                   (graph_.link_to(output.id, i) != nullptr || output.values[i].x != 0.0F);
        };
        if (matters("anisotropy")) {
            define("ANISOTROPY");
        }
        if (matters("depth_offset")) {
            define("DEPTH_OFFSET");
        }
        if (!settings.tangent_normals &&
            graph_.link_to(output.id, *find_pin(output.type->inputs, "normal")) != nullptr) {
            define("WORLD_NORMALS");
        }
        if (settings.transparent() && !settings.fog) {
            define("NO_FOG");
        }
        program_.holes = settings.blend == Blend::Masked;
        if (program_.holes && settings.dither_mask) {
            define("DITHER_MASK");
        }
        if (settings.transparent() && settings.blend != Blend::Modulate &&
            (settings.refraction != Refraction::None || settings.shading == Shading::Thin)) {
            program_.behind = true;
            define("BEHIND", settings.refraction == Refraction::None
                                 ? 1
                                 : static_cast<int>(settings.refraction) + 1);
        }
        program_.settings = settings;
        program_.code = defines_ + functions_ + functions;
        return std::move(program_);
    }

  private:
    /// Begins a function that calculates these inputs of the output node. Returns their GLSL.
    std::vector<std::string> write_inputs(const std::vector<std::size_t>& wanted) {
        body_.clear();
        outputs_.clear();
        for (const NodeId id : in_order(wanted)) {
            add(*graph_.find(id));
        }
        const Node& output = graph_.output();
        std::vector<std::string> results;
        for (const std::size_t i : wanted) {
            const Link* link = graph_.link_to(output.id, i);
            const Pin& pin = output.type->inputs[i];
            results.push_back(converted(link != nullptr ? outputs_.at({link->from, link->output})
                                                        : number(output, pin, i),
                                        pin.size));
        }
        return results;
    }

    /// What these inputs need, each after everything that it uses itself.
    [[nodiscard]] std::vector<NodeId> in_order(const std::vector<std::size_t>& wanted) const {
        struct Step {
            NodeId node;
            bool inputs_done;
        };
        std::vector<NodeId> order;
        std::set<NodeId> seen;
        std::vector<Step> open;
        for (std::size_t i = wanted.size(); i-- > 0;) {
            if (const Link* link = graph_.link_to(graph_.output().id, wanted[i])) {
                open.push_back({link->from, false});
            }
        }
        while (!open.empty()) {
            const Step step = open.back();
            open.pop_back();
            if (step.inputs_done) {
                order.push_back(step.node);
                continue;
            }
            if (!seen.insert(step.node).second) {
                continue;
            }
            open.push_back({step.node, true});
            const Node& node = *graph_.find(step.node);
            for (std::size_t i = node.type->inputs.size(); i-- > 0;) {
                const Link* link = graph_.link_to(node.id, i);
                if (link != nullptr && input_used(graph_, node, i)) {
                    open.push_back({link->from, false});
                }
            }
        }
        return order;
    }

    void problem(const Node& node, std::string text) {
        const Program::Problem found{node.id, std::move(text)};
        if (std::ranges::find(program_.problems, found) == program_.problems.end()) {
            program_.problems.push_back(found);
        }
    }

    Expression number(const Node& node, const Pin& pin, std::size_t input) {
        const int size = pin.size == 0 ? 1 : pin.size;
        if (pin.edit == Pin::Edit::None) {
            return {std::string(pin.code), size};
        }
        // The same number can be needed in both functions.
        const auto [known, is_new] = slots_.try_emplace({node.id, input}, program_.values.size());
        const std::size_t place = known->second;
        if (place >= max_values) {
            problem(node, "This material has too many numbers");
            return {size == 1 ? "0.0" : std::format("{}(0.0)", glsl_type(size)), size};
        }
        if (is_new) {
            program_.values.push_back(node.values[input]);
        }
        const std::string_view part =
            std::string_view("xyzw").substr(0, static_cast<std::size_t>(size));
        return {size == 4 ? std::format("value({})", place)
                          : std::format("value({}).{}", place, part),
                size};
    }

    void add_library(std::string_view names) {
        while (!names.empty()) {
            const std::size_t end = std::min(names.find(' '), names.size());
            if (const std::string_view name = names.substr(0, end); library_.insert(name).second) {
                functions_ += library_code(name);
            }
            names.remove_prefix(std::min(end + 1, names.size()));
        }
    }

    /// Where the picture of a node is, or nothing if it has none.
    std::optional<std::size_t> slot_of(const Node& node) {
        if (!node.picture) {
            problem(node, "Choose a picture");
            return std::nullopt;
        }
        const Program::Picture wanted{*node.picture, node.use, node.wrap};
        const auto known = std::ranges::find(program_.pictures, wanted);
        const auto slot = static_cast<std::size_t>(known - program_.pictures.begin());
        if (known == program_.pictures.end()) {
            if (slot == max_pictures) {
                problem(node, std::format("A material can have {} pictures at most", max_pictures));
                return std::nullopt;
            }
            program_.pictures.push_back(wanted);
        }
        return slot;
    }

    /// Declares a vec4 with what a picture has in one place. `own` says how it is read, and
    /// `source` which picture it is.
    void sample(const std::string& name, const Node& own, const Node& source,
                std::string_view place, std::string_view mip) {
        const bool normals =
            source.use == PictureUse::Normals || source.use == PictureUse::NormalsDirectX;
        const auto slot = slot_of(source);
        if (!slot) {
            body_ += std::format("    vec4 {} = vec4({});\n", name,
                                 normals ? "0.0, 0.0, 1.0, 1.0" : "1.0");
            return;
        }
        body_ += own.mip == MipMode::Level
                     ? std::format("    vec4 {} = textureLod(picture_{}, {}, {});\n", name, *slot,
                                   place, mip)
                 : own.mip == MipMode::Bias
                     ? std::format("    vec4 {} = texture_biased(picture_{}, {}, {});\n", name,
                                   *slot, place, mip)
                     : std::format("    vec4 {} = texture(picture_{}, {});\n", name, *slot, place);
        if (normals) {
            body_ += std::format("    {0}.xyz = {0}.xyz * 2.0 - 1.0;\n", name);
        }
        if (source.use == PictureUse::NormalsDirectX) {
            body_ += std::format("    {0}.y = -{0}.y;\n", name);
        }
    }

    /// For nodes that read a picture, their own or the one at "Tex".
    void add_picture(const Node& node, const std::vector<std::string>& inputs) {
        const auto input = [&](std::string_view key) -> const std::string& {
            return inputs.at(*find_pin(node.type->inputs, key));
        };
        const Link* link = graph_.link_to(node.id, *find_pin(node.type->inputs, "texture"));
        const Node& source = link != nullptr ? *graph_.find(link->from) : node;
        const std::string name = std::format("n{}", node.id);
        if (node.type != &aligned_type()) {
            sample(name, node, source, input("uv"), input("mip"));
            return;
        }
        // From three sides, and the more one faces a side the more it counts.
        body_ += std::format("    vec3 {0}_p = {1} / max({2}, 1e-4);\n"
                             "    vec3 {0}_w = nf_sides({3});\n",
                             name, input("place"), input("size"), input("sharp"));
        sample(name + "_x", node, source, std::format("{0}_p.zy * vec2(1.0, -1.0)", name), "0.0");
        sample(name + "_y", node, source, std::format("{0}_p.xz", name), "0.0");
        sample(name + "_z", node, source, std::format("{0}_p.xy * vec2(1.0, -1.0)", name), "0.0");
        body_ += std::format(
            "    vec4 {0} = {0}_x * {0}_w.x + {0}_y * {0}_w.y + {0}_z * {0}_w.z;\n", name);
    }

    void add(const Node& node) {
        const NodeType& type = *node.type;
        const std::string name = std::format("n{}", node.id);
        std::vector<Expression> inputs;
        int longest = 1;
        for (std::size_t i = 0; i < type.inputs.size(); ++i) {
            const Link* link = graph_.link_to(node.id, i);
            if (type.inputs[i].size == texture_size) {
                inputs.push_back({"", texture_size});
                continue;
            }
            inputs.push_back(link != nullptr && input_used(graph_, node, i)
                                 ? outputs_.at({link->from, link->output})
                                 : number(node, type.inputs[i], i));
            if (type.inputs[i].size != 0 || inputs.back().size == 1) {
                continue;
            }
            if (longest > 1 && longest != inputs.back().size) {
                problem(node,
                        std::format("{} has {} numbers, and {} has {}. They do not fit together",
                                    first_long_, longest, type.inputs[i].name, inputs.back().size));
            } else {
                first_long_ = type.inputs[i].name;
            }
            longest = std::max(longest, inputs.back().size);
        }
        std::vector<std::string> ready;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            const int wanted = type.inputs[i].size;
            ready.push_back(converted(inputs[i], wanted == 0 ? longest : wanted));
        }
        const auto filled_in = [&](std::string_view text) {
            std::string result = replaced(text, "$", name);
            result = replaced(result, "@", glsl_type(longest));
            for (std::size_t i = 0; i < ready.size(); ++i) {
                result = replaced(result, std::format("{{{}}}", type.inputs[i].key), ready[i]);
            }
            return result;
        };

        if (&type == &texture_object_type()) {
            return; // Whoever uses it looks it up.
        }
        program_.moves |= type.moves;
        add_library(type.library);
        if (has_picture(type)) {
            add_picture(node, ready);
        } else if (!type.body.empty()) {
            body_ += "    " + filled_in(type.body) + "\n";
        }
        for (std::size_t i = 0; i < type.outputs.size(); ++i) {
            const Pin& pin = type.outputs[i];
            const int size = pin.size == 0 ? longest : pin.size;
            const std::string variable = std::format("{}_{}", name, i);
            body_ +=
                std::format("    {} {} = {};\n", glsl_type(size), variable, filled_in(pin.code));
            outputs_[{node.id, i}] = {variable, size};
        }
    }

    void set_surface(std::string_view key, const std::string& value) {
        struct Target {
            std::string_view key;
            std::string_view field;
            std::string_view code; ///< {} is the value.
        };
        // Strange numbers would spread over the whole picture, so they end here.
        static constexpr std::array targets{
            Target{"colour", "colour", "max({}, vec3(0.0))"},
            Target{"metallic", "metallic", "{}"},
            Target{"specular", "specular", "clamp({}, 0.0, 1.0)"},
            Target{"roughness", "roughness", "{}"},
            Target{"anisotropy", "anisotropy", "{}"},
            Target{"glow", "emission", "max({}, vec3(0.0))"},
            Target{"opacity", "opacity", "clamp({}, 0.0, 1.0)"},
            Target{"opacity_mask", "mask", "{}"},
            Target{"normal", "normal", "{}"},
            Target{"tangent", "tangent", "{}"},
            Target{"subsurface", "subsurface", "max({}, vec3(0.0))"},
            Target{"custom", "custom", "{}"},
            Target{"custom2", "custom2", "{}"},
            Target{"occlusion", "occlusion", "clamp({}, 0.0, 1.0)"},
            Target{"refraction", "refraction", "{}"},
            Target{"depth_offset", "depth_offset", "{}"},
        };
        const auto target = std::ranges::find(targets, key, &Target::key);
        NF_VERIFY(target != targets.end(), "every input of the output has a place");
        body_ += std::format("    surface.{} = {};\n", target->field,
                             replaced(target->code, "{}", value));
        if (key == "colour" && graph_.settings.fully_rough) {
            body_ += "    surface.roughness = 1.0;\n";
        }
    }

    const Graph& graph_;
    Program program_;
    std::string defines_;
    std::string functions_;
    std::string body_;
    std::string_view first_long_;
    std::set<std::string_view> library_;
    std::map<std::pair<NodeId, std::size_t>, std::size_t> slots_; ///< Of numbers.
    std::map<std::pair<NodeId, std::size_t>, Expression> outputs_;
};

} // namespace

Program make_program(const Graph& graph) { return Writer(graph).write(); }

} // namespace nf::material
