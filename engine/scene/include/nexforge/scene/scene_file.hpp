// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/scene/scene.hpp"

#include <filesystem>
#include <string>
#include <string_view>

// The format is described in docs/scene-format.md.
namespace nf::scene {

/// Raise this when a change would make older versions of NEXFORGE misread a file, and
/// keep reading all earlier versions.
inline constexpr int scene_format_version = 13;

/// Equal scenes give equal text. Fails when a name is not valid UTF-8.
[[nodiscard]] Result<std::string> scene_to_text(const Scene& scene);

/// Accepts text from any source: errors say where the problem is, and nothing in the
/// text can crash the program.
[[nodiscard]] Result<Scene> scene_from_text(std::string_view text);

/// An existing file is replaced only if everything was written.
[[nodiscard]] Status save_scene(const Scene& scene, const std::filesystem::path& path);
[[nodiscard]] Result<Scene> load_scene(const std::filesystem::path& path);

} // namespace nf::scene
