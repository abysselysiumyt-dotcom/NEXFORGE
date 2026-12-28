// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

namespace nf::editor {

/// Keeps copies of unsaved scenes, so that a crash does not lose much.
///
/// Each running Studio has one copy, named after its process. A copy whose process is gone
/// was left behind by a crash, because Studio removes its own when it closes normally.
class Recovery {
  public:
    struct Found {
        std::filesystem::path copy;
        /// Where the scene belongs. Empty if it was never saved.
        std::filesystem::path original;
        /// Folder of the project that was open. Empty if there was none.
        std::filesystem::path project;
    };

    /// `is_running` tells whether a process exists.
    Recovery(std::filesystem::path folder, std::uint32_t process_id,
             std::function<bool(std::uint32_t)> is_running);

    /// Updates the copy if the document has unsaved changes that it does not contain, and
    /// removes it if everything is saved.
    [[nodiscard]] Status update(const Document& document, const std::filesystem::path& project);
    /// Removes this program's own copy.
    void clear();

    /// Copies that a crash left behind.
    [[nodiscard]] std::vector<Found> find() const;
    /// Removes such a copy, unless this program has taken over the file for its own.
    void discard(const Found& found) const;

  private:
    [[nodiscard]] std::filesystem::path own_copy() const;

    std::filesystem::path folder_;
    std::uint32_t process_id_;
    std::function<bool(std::uint32_t)> is_running_;
    bool has_copy_ = false;
    std::uint64_t copied_revision_ = 0;
};

} // namespace nf::editor
