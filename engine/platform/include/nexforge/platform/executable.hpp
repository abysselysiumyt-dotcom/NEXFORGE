// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <filesystem>

namespace nf::platform {

/// The folder that contains the running program. Use this to find files that are
/// shipped with it, since the current folder can be anywhere.
[[nodiscard]] Result<std::filesystem::path> executable_directory();

} // namespace nf::platform
