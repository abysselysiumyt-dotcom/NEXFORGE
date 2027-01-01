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
        for (const NodeId id : in_order()) {
            add(*graph_.find(id));
        }
        program_.code = functions_ + "\nvoid material(inout Surface surface) {\n" + body_ + "}\n";
        return std::move(program_);
    }

  private:
    /// What the output needs, each after everything that it uses itself.
    [[nodiscard]] std::vector<NodeId> in_order() const {
        struct Step {
            NodeId node;
            bool inputs_done;
        };
        std::vector<NodeId> order;
        std::set<NodeId> seen;
        std::vector<Step> open{{graph_.output().id, false}};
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
                if (const Link* link = graph_.link_to(node.id, i)) {
                    open.push_back({link->from, false});
                }
            }
        }
        return order;
    }

    void problem(const Node& node, std::string text) {
        program_.problems.push_back({node.id, std::move(text)});
    }

    Expression number(const Node& node, const Pin& pin, std::size_t input) {
        const int size = pin.size == 0 ? 1 : pin.size;
        if (pin.edit == Pin::Edit::None) {
            return {std::string(pin.code), size};
        }
        const std::size_t place = program_.values.size();
        if (place >= max_values) {
            problem(node, "This material has too many numbers");
            return {size == 1 ? "0.0" : std::format("{}(0.0)", glsl_type(size)), size};
        }
        program_.values.push_back(node.values[input]);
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

    void add_picture(const Node& node, std::string_view uv) {
        const std::string name = std::format("n{}", node.id);
        std::size_t slot = 0;
        if (!node.picture) {
            problem(node, "Choose a picture");
        } else {
            const Program::Picture wanted{*node.picture, node.use};
            const auto known = std::ranges::find(program_.pictures, wanted);
            slot = static_cast<std::size_t>(known - program_.pictures.begin());
            if (known == program_.pictures.end()) {
                if (slot == max_pictures) {
                    problem(node,
                            std::format("A material can have {} pictures at most", max_pictures));
                } else {
                    program_.pictures.push_back(wanted);
                }
            }
        }
        if (!node.picture || slot == max_pictures) {
            const bool normals =
                node.use == PictureUse::Normals || node.use == PictureUse::NormalsDirectX;
            body_ += std::format("    vec4 {} = vec4({});\n", name,
                                 normals ? "0.0, 0.0, 1.0, 1.0" : "1.0");
            return;
        }
        body_ += std::format("    vec4 {} = texture(picture_{}, {});\n", name, slot, uv);
        if (node.use == PictureUse::Normals || node.use == PictureUse::NormalsDirectX) {
            body_ += std::format("    {0}.xyz = {0}.xyz * 2.0 - 1.0;\n", name);
        }
        if (node.use == PictureUse::NormalsDirectX) {
            body_ += std::format("    {0}.y = -{0}.y;\n", name);
        }
    }

    void add(const Node& node) {
        const NodeType& type = *node.type;
        const std::string name = std::format("n{}", node.id);
        std::vector<Expression> inputs;
        int longest = 1;
        for (std::size_t i = 0; i < type.inputs.size(); ++i) {
            const Link* link = graph_.link_to(node.id, i);
            inputs.push_back(link != nullptr ? outputs_.at({link->from, link->output})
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

        if (&type == &output_type()) {
            add_surface(node, ready);
            return;
        }
        program_.moves |= type.moves;
        add_library(type.library);
        if (&type == &picture_type()) {
            add_picture(node, ready[0]);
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

    void add_surface(const Node& node, const std::vector<std::string>& inputs) {
        const auto input = [&](std::string_view key) -> const std::string& {
            return inputs.at(*find_pin(node.type->inputs, key));
        };
        // Strange numbers would spread over the whole picture, so they end here.
        body_ += std::format("    surface.colour = max({}, vec3(0.0));\n", input("colour"));
        body_ += std::format("    surface.metallic = {};\n", input("metallic"));
        body_ += std::format("    surface.roughness = {};\n", input("roughness"));
        body_ += std::format("    surface.emission = max({}, vec3(0.0));\n", input("glow"));
        body_ += std::format("    surface.normal = {};\n", input("normal"));
        body_ += std::format("    surface.occlusion = clamp({}, 0.0, 1.0);\n", input("occlusion"));
        body_ += std::format("    surface.opacity = {};\n", input("opacity"));
        const std::size_t opacity = *find_pin(node.type->inputs, "opacity");
        program_.holes =
            graph_.link_to(node.id, opacity) != nullptr || node.values[opacity].x < 1.0F;
    }

    const Graph& graph_;
    Program program_;
    std::string functions_;
    std::string body_;
    std::string_view first_long_;
    std::set<std::string_view> library_;
    std::map<std::pair<NodeId, std::size_t>, Expression> outputs_;
};

} // namespace

Program make_program(const Graph& graph) { return Writer(graph).write(); }

} // namespace nf::material
