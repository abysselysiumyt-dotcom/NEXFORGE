// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace nf {

/// Reads a whole file. Fails when it is larger than `max_size` bytes.
[[nodiscard]] Result<std::string> read_file(const std::filesystem::path& path,
                                            std::uintmax_t max_size);

/// Replaces a file in one step. If writing fails or the program dies halfway, the
/// previous contents are still there.
[[nodiscard]] Status write_file_atomic(const std::filesystem::path& path, std::string_view data);

} // namespace nf
