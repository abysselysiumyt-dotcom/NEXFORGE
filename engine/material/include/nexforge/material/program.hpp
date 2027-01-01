// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/material/graph.hpp"

#include <string>
#include <vector>

namespace nf::material {

/// Ray cannot use more.
inline constexpr std::size_t max_pictures = 11;
inline constexpr std::size_t max_values = 1024;

/// What a graph means for the GPU. Graphs that only differ in numbers have the same code.
struct Program {
    /// GLSL for ray::Renderer::create_shader().
    std::string code;
    struct Picture {
        AssetId id;
        PictureUse use = PictureUse::Colour;
        Wrap wrap = Wrap::Repeat;
        friend bool operator==(const Picture&, const Picture&) = default;
    };
    std::vector<Picture> pictures;
    std::vector<Vec4> values;
    Settings settings;
    bool holes = false;  ///< It sets the mask.
    bool offset = false; ///< It moves the surface.
    bool behind = false; ///< It looks at what is behind it.
    bool moves = false;  ///< It looks different as time goes on.

    /// Something that is wrong with a node. Then it is ignored: the code always works.
    struct Problem {
        NodeId node = 0;
        std::string text;
        friend bool operator==(const Problem&, const Problem&) = default;
    };
    std::vector<Problem> problems;
};

[[nodiscard]] Program make_program(const Graph& graph);

} // namespace nf::material
