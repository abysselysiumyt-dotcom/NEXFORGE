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
    EntityId subject() const override { return subtree_.root(); }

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
    EntityId subject() const override { return id_; }

    bool absorb(const Command& newer) override {
        const auto* other = dynamic_cast<const PropertyCommand*>(&newer);
        if (other == nullptr || other->id_ != id_) {
            return false;
        }
        after_ = other->after_;
        return true;
    }

  private:
    EntityId id_;
    T before_;
    T after_;
};

using Shape = std::optional<scene::ShapeComponent>;

void set_name(Scene& scene, Entity entity, const std::string& name) {
    scene.set_name(entity, name);
}
void set_local(Scene& scene, Entity entity, const scene::Transform& local) {
    require(scene.set_local(entity, local));
}
void set_shape(Scene& scene, Entity entity, const Shape& shape) {
    require(scene.set_shape(entity, shape));
}
void set_placement(Scene& scene, Entity entity, const Placement& placement) {
    require(scene.set_parent(entity, scene.find(placement.parent), scene::ReparentMode::KeepLocal));
    scene.set_sibling_index(entity, placement.index);
    require(scene.set_local(entity, placement.local));
}

} // namespace

Subtree Subtree::copy_from(const Scene& scene, Entity root) {
    Subtree result;
    result.index_ = scene.sibling_index(root);
    std::vector<Entity> pending{root};
    while (!pending.empty()) {
        const Entity entity = pending.back();
        pending.pop_back();
        const Entity parent = scene.parent(entity);
        result.entities_.push_back({scene.id(entity),
                                    parent == Entity{} ? EntityId{} : scene.id(parent),
                                    scene.name(entity), scene.local(entity), scene.shape(entity)});
        // Reversed, so that siblings come out in their order.
        const auto children = scene.children(entity);
        pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    return result;
}

Subtree Subtree::single(std::string name, const scene::Transform& local,
                        std::optional<scene::ShapeComponent> shape, EntityId parent,
                        std::size_t index) {
    Subtree result;
    result.index_ = index;
    result.entities_.push_back({EntityId::generate(), parent, std::move(name), local, shape});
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
}

void Subtree::add_to(Scene& scene) const {
    for (const Data& data : entities_) {
        const auto entity = scene.create_with_id(data.id, data.name, scene.find(data.parent));
        NF_VERIFY(entity.ok(), "a recorded entity is already in the scene");
        require(scene.set_local(entity.value(), data.local));
        require(scene.set_shape(entity.value(), data.shape));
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

std::unique_ptr<Command> make_transform_command(std::string label, EntityId id,
                                                const scene::Transform& before,
                                                const scene::Transform& after) {
    return std::make_unique<PropertyCommand<scene::Transform, set_local>>(std::move(label), id,
                                                                          before, after);
}

std::unique_ptr<Command> make_shape_command(std::string label, EntityId id, const Shape& before,
                                            const Shape& after) {
    return std::make_unique<PropertyCommand<Shape, set_shape>>(std::move(label), id, before, after);
}

std::unique_ptr<Command> make_reparent_command(std::string label, EntityId id, Placement before,
                                               Placement after) {
    return std::make_unique<PropertyCommand<Placement, set_placement>>(std::move(label), id, before,
                                                                       after);
}

} // namespace nf::editor
