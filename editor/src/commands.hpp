// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <memory>
#include <string>
#include <vector>

namespace nf::editor {

/// One change to a scene. Document guarantees that apply() and revert() alternate and
/// that the scene is always in the state that the command expects. So neither can fail.
class Command {
  public:
    explicit Command(std::string label) : label_(std::move(label)) {}
    Command(const Command&) = delete;
    Command& operator=(const Command&) = delete;
    virtual ~Command() = default;

    [[nodiscard]] const std::string& label() const { return label_; }

    virtual void apply(scene::Scene& scene) = 0;
    virtual void revert(scene::Scene& scene) = 0;
    /// The entities to select afterwards, if they exist then. None keeps the selection.
    [[nodiscard]] virtual std::vector<scene::EntityId> subjects() const = 0;
    /// Takes over the result of a newer command, which was applied already, if both can
    /// be undone together. Returns whether it did.
    [[nodiscard]] virtual bool absorb(const Command& /*newer*/) { return false; }
    /// Whether absorb() would succeed.
    [[nodiscard]] virtual bool can_absorb(const Command& /*newer*/) const { return false; }

  private:
    std::string label_;
};

/// An entity with everything below it, detached from any scene.
class Subtree {
  public:
    [[nodiscard]] static Subtree copy_from(const scene::Scene& scene, scene::Entity root);
    [[nodiscard]] static Subtree single(std::string name, const scene::Transform& local,
                                        const scene::Components& components, scene::EntityId parent,
                                        std::size_t index);
    /// Gives every entity a new ID, so that it can be added as a copy. Bones that are part of it
    /// then bend the copy.
    void renew_ids();
    /// Gives the first entity this ID. Only for single().
    void set_root(scene::EntityId id) { entities_.front().id = id; }
    void set_index(std::size_t index) { index_ = index; }
    /// Puts it at the top level, there.
    void place_at(Vec3 position) {
        entities_.front().parent = {};
        entities_.front().local.position = position;
    }
    void set_parent(scene::EntityId parent) { entities_.front().parent = parent; }

    [[nodiscard]] scene::EntityId root() const { return entities_.front().id; }
    void add_to(scene::Scene& scene) const;
    void remove_from(scene::Scene& scene) const;

  private:
    struct Data {
        scene::EntityId id;
        scene::EntityId parent;
        std::string name;
        scene::Transform local;
        scene::Components components;
    };
    std::vector<Data> entities_; ///< Parents come before their children.
    std::size_t index_ = 0;      ///< Of the root among its siblings.
};

[[nodiscard]] std::unique_ptr<Command> make_create_command(std::string label, Subtree subtree);
[[nodiscard]] std::unique_ptr<Command> make_destroy_command(std::string label, Subtree subtree);
[[nodiscard]] std::unique_ptr<Command> make_rename_command(std::string label, scene::EntityId id,
                                                           std::string before, std::string after);
/// Everything about an entity apart from its name and place in the hierarchy.
struct EntityState {
    scene::Components components;
    scene::Transform local;
    friend bool operator==(const EntityState&, const EntityState&) = default;
};
/// Only absorbs newer commands with the same label.
[[nodiscard]] std::unique_ptr<Command> make_state_command(std::string label, scene::EntityId id,
                                                          EntityState before, EntityState after);
[[nodiscard]] std::unique_ptr<Command> make_timeline_command(std::string label,
                                                             const scene::Timeline& before,
                                                             const scene::Timeline& after);

/// Does several things as one step. Reverts them in the opposite order.
[[nodiscard]] std::unique_ptr<Command>
make_group_command(std::string label, std::vector<std::unique_ptr<Command>> commands);

/// Where an entity is in the hierarchy.
struct Placement {
    scene::EntityId parent;
    std::size_t index = 0;
    scene::Transform local;
    /// Keys are relative to the parent, so they change with it.
    std::optional<scene::AnimationComponent> animation;
};
[[nodiscard]] std::unique_ptr<Command> make_reparent_command(std::string label, scene::EntityId id,
                                                             Placement before, Placement after);

} // namespace nf::editor
