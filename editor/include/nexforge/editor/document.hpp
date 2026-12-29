// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nf::editor {

class Command;

/// An open scene file: the scene, what is selected, and everything that can be undone.
///
/// Panels change the scene only through this class, so that every change can be undone.
/// Entities are named by their permanent IDs, because undoing a deletion brings back the
/// same entity under a new handle.
class Document {
  public:
    /// A new scene with a ground and a cube.
    Document();
    [[nodiscard]] static Result<Document> open(const std::filesystem::path& path);

    /// Opens a copy that was kept for recovery. It counts as unsaved, and saving goes to
    /// the original path.
    [[nodiscard]] static Result<Document> recover(const std::filesystem::path& copy,
                                                  const std::filesystem::path& original);

    Document(Document&&) noexcept;
    Document& operator=(Document&&) noexcept;
    ~Document();

    [[nodiscard]] const scene::Scene& scene() const { return scene_; }

    /// Empty until the scene was saved for the first time.
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    [[nodiscard]] Status save(const std::filesystem::path& path);
    /// False again when changes since the last save were undone.
    [[nodiscard]] bool has_unsaved_changes() const { return revision() != saved_revision_; }

    /// Identifies the state of the scene. Differs after every change, and is the same again
    /// after undoing it.
    [[nodiscard]] std::uint64_t revision() const {
        return position_ == 0 ? first_revision_ : history_[position_ - 1].revision;
    }

    /// In the order in which they were selected. Never names an entity that is gone.
    [[nodiscard]] const std::vector<scene::EntityId>& selected() const { return selected_; }
    /// The one that was selected last. Not valid when nothing is selected.
    [[nodiscard]] scene::EntityId selection() const {
        return selected_.empty() ? scene::EntityId{} : selected_.back();
    }
    [[nodiscard]] bool is_selected(scene::EntityId id) const;
    /// Selects only this one, or nothing if the ID is not valid.
    void select(scene::EntityId id);
    /// Adds to the selection, or removes from it.
    void toggle_selected(scene::EntityId id);
    /// The selected entities without those below another selected one. Changing these
    /// changes the others along with them.
    [[nodiscard]] std::vector<scene::EntityId> selected_roots() const;

    // --- Changes. Ones that would change nothing are not recorded. Ones that name an
    // --- entity which does not exist fail.

    /// Adds an entity and selects it. A parent that is not valid means the top level.
    [[nodiscard]] Result<scene::EntityId> create(std::string name,
                                                 std::optional<scene::ShapeComponent> shape,
                                                 scene::EntityId parent = {},
                                                 const scene::Transform& local = {});
    [[nodiscard]] Result<scene::EntityId> create(std::string name,
                                                 const scene::Components& components,
                                                 scene::EntityId parent = {},
                                                 const scene::Transform& local = {});
    /// Copies an entity with everything below it, next to the original, and selects it.
    [[nodiscard]] Result<scene::EntityId> duplicate(scene::EntityId id);
    [[nodiscard]] Status destroy(scene::EntityId id);
    [[nodiscard]] Status rename(scene::EntityId id, std::string name);
    [[nodiscard]] Status set_transform(scene::EntityId id, const scene::Transform& transform);
    [[nodiscard]] Status set_shape(scene::EntityId id,
                                   const std::optional<scene::ShapeComponent>& shape);
    [[nodiscard]] Status set_components(scene::EntityId id, const scene::Components& components);
    /// Several at once, as one step. The verb is for the undo menu, for example "Rotate".
    [[nodiscard]] Status
    set_transforms(const std::vector<std::pair<scene::EntityId, scene::Transform>>& changes,
                   const std::string& verb = "Move");
    [[nodiscard]] Status destroy_selected();
    /// Selects the copies.
    [[nodiscard]] Status duplicate_selected();
    /// Keeps the place in the world. A parent that is not valid means the top level.
    [[nodiscard]] Status reparent(scene::EntityId id, scene::EntityId parent);

    /// Changes of the same kind to the same entity are undone in one step until this is
    /// called. Call it when the user lets go of the mouse.
    void end_gesture() { ++gesture_; }
    /// Takes back what was changed since the last end_gesture(), as if it never happened.
    void cancel_gesture();

    [[nodiscard]] bool can_undo() const { return position_ > 0; }
    [[nodiscard]] bool can_redo() const { return position_ < history_.size(); }
    /// What would be undone or redone, for example "Move Cube". Empty if nothing.
    [[nodiscard]] std::string undo_label() const;
    [[nodiscard]] std::string redo_label() const;
    void undo();
    void redo();

  private:
    struct Entry {
        std::unique_ptr<Command> command;
        std::uint64_t revision; ///< Of the scene after the command.
        std::uint64_t gesture;
    };

    [[nodiscard]] Result<scene::Entity> find(scene::EntityId id) const;
    /// Applies a command and records it.
    void execute(std::unique_ptr<Command> command);
    void select_all(const std::vector<scene::EntityId>& ids);
    scene::Scene scene_;
    std::filesystem::path path_;
    std::vector<scene::EntityId> selected_;
    std::vector<Entry> history_;
    std::size_t position_ = 0; ///< How many entries are applied; the rest can be redone.
    std::uint64_t next_revision_ = 1;
    std::uint64_t first_revision_ = 0;
    std::uint64_t saved_revision_ = 0;
    std::uint64_t gesture_ = 0;
};

} // namespace nf::editor
