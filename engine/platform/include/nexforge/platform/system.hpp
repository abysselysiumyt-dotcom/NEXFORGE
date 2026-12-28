// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nf::platform {

/// The folder that contains the running program. Use this to find files that are
/// shipped with it, since the current folder can be anywhere.
[[nodiscard]] Result<std::filesystem::path> executable_directory();

/// The user's own folder.
[[nodiscard]] Result<std::filesystem::path> home_directory();

/// The folder for NEXFORGE's settings and logs. Creates it if necessary.
[[nodiscard]] Result<std::filesystem::path> settings_directory();

/// The program's arguments as UTF-8, without its name. On Windows, main() gets them in
/// a form that loses characters outside the system's language.
[[nodiscard]] std::vector<std::string> command_line(int argc, const char* const* argv);

/// Identifies this running program among all others.
[[nodiscard]] std::uint32_t process_id();
/// Whether a program with this ID is running. IDs are reused after a while.
[[nodiscard]] bool process_running(std::uint32_t id);

/// Tells the user why the program cannot go on, also when it has no console.
void show_fatal_error(const std::string& title, const std::string& message);

} // namespace nf::platform
