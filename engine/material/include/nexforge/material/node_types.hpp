// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace nf::material {

/// Groups of nodes, in the order of the menu.
enum class Category { Output, Pictures, Values, Surface, Patterns, Maths, Vectors, Colours, Other };
[[nodiscard]] std::string_view name_of(Category category);
inline constexpr int category_count = 9;

/// The size of a pin that stands for a whole picture.
inline constexpr int texture_size = -1;

/// One input or output of a node.
struct Pin {
    /// How the number of an input is edited while nothing is connected to it.
    enum class Edit {
        None, ///< It has none. Something else is used then, such as the texture coordinates.
        Number,
        Positive,
        Fraction, ///< From 0 to 1.
        Count,    ///< A whole number from 1.
        Angle,
        Vector,
        Colour,
    };

    std::string_view key; ///< In files. Never change one.
    std::string_view name;
    /// How many numbers it has, from 1 to 4, or texture_size. For 0, it has as many as the
    /// longest input with 0.
    int size = 0;
    Edit edit = Edit::Number;
    Vec4 start = {};
    bool linkable = true; ///< Otherwise it is a setting, and cannot be connected.
    /// For outputs: the GLSL. For inputs: what is used when nothing is connected and there is
    /// no number.
    std::string_view code = {};
};

/// A kind of node. In `body` and the code of outputs, "{key}" stands for an input, "$" for a
/// name that only this node uses, and "@" for the GLSL type of the longest input.
struct NodeType {
    std::string_view key; ///< In files. Never change one.
    std::string_view name;
    std::string_view help;
    Category category = Category::Other;
    std::vector<Pin> inputs;
    std::vector<Pin> outputs;
    std::string_view body = {};
    /// Names of pieces of GLSL that it needs, separated by spaces.
    std::string_view library = {};
    bool moves = false; ///< It changes with time.
};

/// All kinds of nodes. They stay where they are.
[[nodiscard]] std::span<const NodeType> node_types();
/// Null if there is no such type.
[[nodiscard]] const NodeType* find_type(std::string_view key);
/// The number of the input with this key.
[[nodiscard]] std::optional<std::size_t> find_pin(std::span<const Pin> pins, std::string_view key);

// Types that need special treatment.
[[nodiscard]] const NodeType& output_type();
[[nodiscard]] const NodeType& picture_type();
[[nodiscard]] const NodeType& texture_object_type();
[[nodiscard]] const NodeType& aligned_type();
/// Whether nodes of a type can have a picture of their own.
[[nodiscard]] bool has_picture(const NodeType& type);
[[nodiscard]] const NodeType& comment_type();

/// The GLSL function library.
[[nodiscard]] std::string_view library_code(std::string_view name);

} // namespace nf::material
