// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "file_browser.hpp"
#include "nexforge/editor/settings.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace nf::editor {

/// What one sees without a project: make one, open one, or pick a recent one.
class StartScreen {
  public:
    struct Choice {
        enum class Kind { Create, Open, WithoutProject } kind;
        std::filesystem::path folder;
        std::string name; ///< Only for Create.
    };

    /// Shown until the next attempt, for example when a project could not be opened.
    void set_problem(std::string problem) { problem_ = std::move(problem); }
    /// May remove projects from the list, on the user's request.
    [[nodiscard]] std::optional<Choice> draw(Settings& settings, bool& settings_changed);

  private:
    FileBrowser browser_;
    std::string name_ = "My Game";
    std::string location_; ///< UTF-8. Filled in on first use.
    std::string problem_;
};

} // namespace nf::editor
