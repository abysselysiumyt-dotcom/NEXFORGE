// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/material/graph.hpp"

#include <filesystem>
#include <string>
#include <string_view>

// The format is described in docs/material-format.md.
namespace nf::material {

inline constexpr std::string_view material_file_extension = ".nfmaterial";
/// Works like scene::scene_format_version.
inline constexpr int material_format_version = 1;

/// The same graph always gives the same text.
[[nodiscard]] std::string write_material(const Graph& graph);
/// Never gives a graph that breaks the rules of Graph, whatever the text is.
[[nodiscard]] Result<Graph> read_material(std::string_view text);

[[nodiscard]] Status save_material(const Graph& graph, const std::filesystem::path& path);
[[nodiscard]] Result<Graph> load_material(const std::filesystem::path& path);

} // namespace nf::material
