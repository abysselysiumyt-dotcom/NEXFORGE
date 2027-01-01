// SPDX-License-Identifier: Apache-2.0
#include "commands.hpp"

#include <unordered_map>

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;
using scene::Scene;

void require(const Status& status) {
    NF_VERIFY(status.ok(), "a recorded change does not fit the scene");
}

class SubtreeCommand final : public Command {
  public:
    SubtreeCommand(std::string label, Subtree subtree, bool creates)
        : Command(std::move(label)), subtree_(std::move(subtree)), creates_(creates) {}

    void apply(Scene& scene) override { change(scene, creates_); }
    void revert(Scene& scene) override { change(scene, !creates_); }
    std::vector<EntityId> subjects() const override { return {subtree_.root()}; }

  private:
    void change(Scene& scene, bool add) const {
        if (add) {
            subtree_.add_to(scene);
        } else {
            subtree_.remove_from(scene);
        }
    }

    Subtree subtree_;
    bool creates_;
};

/// Changes one property of one entity. `Set` writes the property.
template <typename T, void (*Set)(Scene&, Entity, const T&)>
class PropertyCommand final : public Command {
  public:
    PropertyCommand(std::string label, EntityId id, T before, T after)
        : Command(std::move(label)), id_(id), before_(std::move(before)), after_(std::move(after)) {
    }

    void apply(Scene& scene) override { Set(scene, scene.find(id_), after_); }
    void revert(Scene& scene) override { Set(scene, scene.find(id_), before_); }
    std::vector<EntityId> subjects() const override { return {id_}; }

    bool can_absorb(const Command& newer) const override {
        const auto* other = dynamic_cast<const PropertyCommand*>(&newer);
        return other != nullptr && other->id_ == id_ && other->label() == label();
    }
    bool absorb(const Command& newer) override {
        if (!can_absorb(newer)) {
            return false;
        }
        after_ = dynamic_cast<const PropertyCommand&>(newer).after_;
        return true;
    }

  private:
    EntityId id_;
    T before_;
    T after_;
};

class GroupCommand final : public Command {
  public:
    GroupCommand(std::string label, std::vector<std::unique_ptr<Command>> commands)
        : Command(std::move(label)), commands_(std::move(commands)) {}

    void apply(Scene& scene) override {
        for (const auto& command : commands_) {
            command->apply(scene);
        }
    }
    void revert(Scene& scene) override {
        for (auto command = commands_.rbegin(); command != commands_.rend(); ++command) {
            (*command)->revert(scene);
        }
    }
    std::vector<EntityId> subjects() const override {
        std::vector<EntityId> result;
        for (const auto& command : commands_) {
            for (const EntityId id : command->subjects()) {
                result.push_back(id);
            }
        }
        return result;
    }

    bool absorb(const Command& newer) override {
        const auto* other = dynamic_cast<const GroupCommand*>(&newer);
        if (other == nullptr || other->subjects() != subjects() ||
            !commands_.front()->can_absorb(*other->commands_.front())) {
            return false;
        }
        for (std::size_t i = 0; i < commands_.size(); ++i) {
            NF_VERIFY(commands_[i]->absorb(*other->commands_[i]),
                      "all commands in a group are of one kind");
        }
        return true;
    }
    bool can_absorb(const Command& /*newer*/) const override { return false; }

  private:
    std::vector<std::unique_ptr<Command>> commands_; ///< Never empty, all of one kind.
};

void set_name(Scene& scene, Entity entity, const std::string& name) {
    scene.set_name(entity, name);
}
void set_state(Scene& scene, Entity entity, const EntityState& state) {
    require(scene.set_components(entity, state.components));
    require(scene.set_local(entity, state.local));
}
void set_placement(Scene& scene, Entity entity, const Placement& placement) {
    require(scene.set_parent(entity, scene.find(placement.parent), scene::ReparentMode::KeepLocal));
    scene.set_sibling_index(entity, placement.index);
    require(scene.set_local(entity, placement.local));
    scene::Components components = scene.components(entity);
    components.animation = placement.animation;
    require(scene.set_components(entity, components));
}

class TimelineCommand final : public Command {
  public:
    TimelineCommand(std::string label, const scene::Timeline& before, const scene::Timeline& after)
        : Command(std::move(label)), before_(before), after_(after) {}

    void apply(Scene& scene) override { require(scene.set_timeline(after_)); }
    void revert(Scene& scene) override { require(scene.set_timeline(before_)); }
    std::vector<EntityId> subjects() const override { return {}; }
    bool can_absorb(const Command& newer) const override {
        return dynamic_cast<const TimelineCommand*>(&newer) != nullptr;
    }
    bool absorb(const Command& newer) override {
        const auto* other = dynamic_cast<const TimelineCommand*>(&newer);
        if (other != nullptr) {
            after_ = other->after_;
        }
        return other != nullptr;
    }

  private:
    scene::Timeline before_;
    scene::Timeline after_;
};

} // namespace

Subtree Subtree::copy_from(const Scene& scene, Entity root) {
    Subtree result;
    result.index_ = scene.sibling_index(root);
    std::vector<Entity> pending{root};
    while (!pending.empty()) {
        const Entity entity = pending.back();
        pending.pop_back();
        const Entity parent = scene.parent(entity);
        result.entities_.push_back(
            {scene.id(entity), parent == Entity{} ? EntityId{} : scene.id(parent),
             scene.name(entity), scene.local(entity), scene.components(entity)});
        // Reversed, so that siblings come out in their order.
        const auto children = scene.children(entity);
        pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    return result;
}

Subtree Subtree::single(std::string name, const scene::Transform& local,
                        const scene::Components& components, EntityId parent, std::size_t index) {
    Subtree result;
    result.index_ = index;
    result.entities_.push_back({EntityId::generate(), parent, std::move(name), local, components});
    return result;
}

void Subtree::renew_ids() {
    std::unordered_map<EntityId, EntityId, scene::EntityIdHash> new_ids;
    for (Data& entity : entities_) {
        const EntityId id = EntityId::generate();
        new_ids.emplace(entity.id, id);
        entity.id = id;
        // The root keeps its parent, which is not part of the copy.
        if (const auto parent = new_ids.find(entity.parent); parent != new_ids.end()) {
            entity.parent = parent->second;
        }
    }
    for (Data& entity : entities_) {
        if (entity.components.skin) {
            for (scene::SkinComponent::Bone& bone : entity.components.skin->bones) {
                if (const auto found = new_ids.find(bone.bone); found != new_ids.end()) {
                    bone.bone = found->second;
                }
            }
        }
    }
}

void Subtree::add_to(Scene& scene) const {
    for (const Data& data : entities_) {
        const auto entity = scene.create_with_id(data.id, data.name, scene.find(data.parent));
        NF_VERIFY(entity.ok(), "a recorded entity is already in the scene");
        require(scene.set_local(entity.value(), data.local));
        require(scene.set_components(entity.value(), data.components));
    }
    scene.set_sibling_index(scene.find(root()), index_);
}

void Subtree::remove_from(Scene& scene) const { scene.destroy(scene.find(root())); }

std::unique_ptr<Command> make_create_command(std::string label, Subtree subtree) {
    return std::make_unique<SubtreeCommand>(std::move(label), std::move(subtree), true);
}

std::unique_ptr<Command> make_destroy_command(std::string label, Subtree subtree) {
    return std::make_unique<SubtreeCommand>(std::move(label), std::move(subtree), false);
}

std::unique_ptr<Command> make_rename_command(std::string label, EntityId id, std::string before,
                                             std::string after) {
    return std::make_unique<PropertyCommand<std::string, set_name>>(
        std::move(label), id, std::move(before), std::move(after));
}

std::unique_ptr<Command> make_state_command(std::string label, EntityId id, EntityState before,
                                            EntityState after) {
    return std::make_unique<PropertyCommand<EntityState, set_state>>(
        std::move(label), id, std::move(before), std::move(after));
}

std::unique_ptr<Command> make_timeline_command(std::string label, const scene::Timeline& before,
                                               const scene::Timeline& after) {
    return std::make_unique<TimelineCommand>(std::move(label), before, after);
}

std::unique_ptr<Command> make_group_command(std::string label,
                                            std::vector<std::unique_ptr<Command>> commands) {
    NF_VERIFY(!commands.empty(), "a group needs something to do");
    return std::make_unique<GroupCommand>(std::move(label), std::move(commands));
}

std::unique_ptr<Command> make_reparent_command(std::string label, EntityId id, Placement before,
                                               Placement after) {
    return std::make_unique<PropertyCommand<Placement, set_placement>>(std::move(label), id, before,
                                                                       after);
}

} // namespace nf::editor
