// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/scene.hpp"
#include "nexforge/scene/water.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nf::editor {

class Command;
class Subtree;

/// What the animation of an entity becomes. Nothing removes it.
struct AnimationChange {
    scene::EntityId entity;
    std::optional<scene::AnimationComponent> animation;
};

/// Several changes that belong together. They are made in this order.
struct SceneEdit {
    /// With everything below them.
    std::vector<scene::EntityId> destroy = {};
    struct New {
        scene::EntityId id;
        scene::EntityId parent; ///< May be one that comes before in this list.
        std::string name;
        scene::Transform local;
        scene::Components components;
    };
    std::vector<New> create = {};
    struct Change {
        scene::EntityId id;
        scene::Transform local;
        scene::Components components;
    };
    std::vector<Change> change = {};
};

/// An open scene file: the scene, what is selected, and everything that can be undone.
///
/// Panels change the scene only through this class, so that every change can be undone.
/// Entities are named by their permanent IDs, because undoing a deletion brings back the
/// same entity under a new handle.
class Document {
  public:
    /// A new scene with a ground, a cube and a sky.
    Document();
    [[nodiscard]] static Result<Document> open(const std::filesystem::path& path);

    /// Opens a copy that was kept for recovery. It counts as unsaved, and saving goes to
    /// the original path.
    [[nodiscard]] static Result<Document> recover(const std::filesystem::path& copy,
                                                  const std::filesystem::path& original);

    Document(Document&&) noexcept;
    Document& operator=(Document&&) noexcept;
    ~Document();

    /// Animated entities are where they are at time().
    [[nodiscard]] const scene::Scene& scene() const { return scene_; }
    /// The same at the beginning, which is what files contain.
    [[nodiscard]] scene::Scene scene_to_save() const;

    /// The place on the timeline that is shown. Moving it is not a change.
    [[nodiscard]] float time() const { return time_; }
    /// Limited to the timeline.
    void set_time(float time);

    /// Empty until the scene was saved for the first time.
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    [[nodiscard]] Status save(const std::filesystem::path& path);
    /// The file is somewhere else now.
    void follow(const std::filesystem::path& path) { path_ = path; }

    /// From now on, everything belongs below this entity, which cannot be deleted. New things and
    /// things that are moved to the top level go there. This is how files of effects work, which
    /// have exactly one entity at the top level.
    void keep_together(scene::EntityId root) { root_ = root; }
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
    /// Adds a sky with a sun, a moon, clouds and fog, and selects it.
    scene::EntityId create_sky();
    /// Adds a ready-made effect at this place, and selects it.
    scene::EntityId create_effect(scene::Effect effect, Vec3 place);
    /// The same for water.
    scene::EntityId create_water(scene::WaterKind kind, Vec3 place);
    /// Adds a copy of the first entity of another scene with everything below it, and selects it.
    /// The scene must have one.
    scene::EntityId insert(const scene::Scene& from, Vec3 place);
    /// An entity with everything below it, alone in a scene and at its middle.
    [[nodiscard]] Result<scene::Scene> extract(scene::EntityId id) const;
    /// Copies an entity with everything below it, next to the original, and selects it.
    [[nodiscard]] Result<scene::EntityId> duplicate(scene::EntityId id);
    [[nodiscard]] Status destroy(scene::EntityId id);
    [[nodiscard]] Status rename(scene::EntityId id, std::string name);
    /// What is animated already gets a key at time(). The rest changes for all times.
    [[nodiscard]] Status set_transform(scene::EntityId id, const scene::Transform& transform);
    [[nodiscard]] Status set_shape(scene::EntityId id,
                                   const std::optional<scene::ShapeComponent>& shape);
    [[nodiscard]] Status set_components(scene::EntityId id, const scene::Components& components);
    /// Gives a shape another mesh, which makes it a modeled one. Its weights move along. Changes
    /// with the same label belong together until end_gesture().
    [[nodiscard]] Status set_mesh(scene::EntityId id, scene::MeshRef mesh,
                                  const std::string& label);
    /// As one step. The selection stays, apart from what is gone. Edits that only change the same
    /// entities belong together until end_gesture().
    [[nodiscard]] Status apply(const SceneEdit& edit, const std::string& label);
    /// Several at once, as one step. The verb is for the undo menu, for example "Rotate".
    [[nodiscard]] Status
    set_transforms(const std::vector<std::pair<scene::EntityId, scene::Transform>>& changes,
                   const std::string& verb = "Move");
    /// Sets keys at time() to where the entities are now.
    [[nodiscard]] Status add_keys(const std::vector<scene::EntityId>& ids,
                                  const std::vector<scene::Channel>& channels);
    /// Several as one step. Entities stay where they are when they lose their animation. The
    /// selection does not change.
    [[nodiscard]] Status set_animations(const std::vector<AnimationChange>& changes,
                                        const std::string& label);
    [[nodiscard]] Status set_timeline(const scene::Timeline& timeline);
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
    /// Selects what a command was about, if it was about any entity.
    void select_subjects(const Command& command);
    /// Puts animated entities where they belong, after anything may have changed.
    void pose();
    /// Where things without a parent go.
    [[nodiscard]] scene::EntityId home(scene::EntityId parent) const {
        return parent.valid() ? parent : root_;
    }
    /// Adds something at this place of the world.
    scene::EntityId add(Subtree subtree, const std::string& name, Vec3 place);
    [[nodiscard]] Status refuse_root(const std::vector<scene::EntityId>& ids) const;

    scene::Scene scene_;
    scene::EntityId root_; ///< See keep_together().
    std::filesystem::path path_;
    std::vector<scene::EntityId> selected_;
    std::vector<Entry> history_;
    std::size_t position_ = 0; ///< How many entries are applied; the rest can be redone.
    std::uint64_t next_revision_ = 1;
    std::uint64_t first_revision_ = 0;
    std::uint64_t saved_revision_ = 0;
    std::uint64_t gesture_ = 0;
    float time_ = 0.0F;
};

} // namespace nf::editor
