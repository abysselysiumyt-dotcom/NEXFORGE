// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/material/graph.hpp"

#include <span>
#include <string_view>

namespace nf::material {

/// A ready-made material to begin with. Its nodes are only placed roughly.
struct Template {
    std::string_view name;
    std::string_view help;
    Graph (*make)();
};
/// The first one is plain.
[[nodiscard]] std::span<const Template> templates();

} // namespace nf::material
