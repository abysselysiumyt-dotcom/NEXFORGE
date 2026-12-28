// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/scene/entity_id.hpp"
#include "nexforge/scene/transform.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace nf::scene {

struct EntityTag;
/// Refers to an entity in one Scene in memory. It is quick to use but means nothing
/// in a file or in another scene; use EntityId for that.
using Entity = Handle<EntityTag>;

/// Built-in shapes, all about one metre in size. Imported meshes will be added
/// together with the asset database.
enum class Shape { Cube, Sphere, Plane };

/// Makes an entity visible.
struct ShapeComponent {
    Shape shape = Shape::Cube;
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light.

    friend bool operator==(const ShapeComponent&, const ShapeComponent&) = default;
};

enum class ReparentMode {
    KeepLocal, ///< The entity moves along to its new parent.
    KeepWorld, ///< The entity stays where it is in the world.
};

/// The entities being edited, arranged as a tree in which order matters.
///
/// Functions that read or change a single entity require that it exists and end the
/// program otherwise. Check exists() first if you are not sure. Not thread-safe.
class Scene {
  public:
    /// Adds an entity as the last child of `parent`, or at the top level if that is
    /// the default handle.
    Entity create(std::string name, Entity parent = {});
    /// The same with a known ID, for loading and undo. Fails when the ID is not valid
    /// or already used in this scene.
    [[nodiscard]] Result<Entity> create_with_id(EntityId id, std::string name, Entity parent = {});
    /// Removes an entity and everything below it.
    void destroy(Entity entity);

    [[nodiscard]] bool exists(Entity entity) const { return entities_.find(entity) != nullptr; }
    [[nodiscard]] std::size_t size() const { return by_id_.size(); }
    /// The default handle when there is no such entity.
    [[nodiscard]] Entity find(EntityId id) const;

    [[nodiscard]] EntityId id(Entity entity) const { return get(entity).id; }
    [[nodiscard]] const std::string& name(Entity entity) const { return get(entity).name; }
    void set_name(Entity entity, std::string name) { get(entity).name = std::move(name); }

    /// Relative to the parent.
    [[nodiscard]] const Transform& local(Entity entity) const { return get(entity).local; }
    /// Fails, without changing anything, when the transform is not valid().
    [[nodiscard]] Status set_local(Entity entity, const Transform& transform);
    [[nodiscard]] Mat4 world_matrix(Entity entity) const;

    [[nodiscard]] const std::optional<ShapeComponent>& shape(Entity entity) const {
        return get(entity).shape;
    }
    /// Nothing makes the entity invisible. Fails, without changing anything, when the
    /// colour is not finite.
    [[nodiscard]] Status set_shape(Entity entity, std::optional<ShapeComponent> shape);

    /// The default handle for entities at the top level.
    [[nodiscard]] Entity parent(Entity entity) const { return get(entity).parent; }
    /// Valid until the hierarchy changes. The default handle gives the top level.
    [[nodiscard]] std::span<const Entity> children(Entity entity) const;
    /// The place among its siblings, counted from 0.
    [[nodiscard]] std::size_t sibling_index(Entity entity) const;
    /// Moves an entity among its siblings. Too large an index means the end.
    void set_sibling_index(Entity entity, std::size_t index);
    /// Whether `ancestor` is above `entity`. An entity is not its own ancestor.
    [[nodiscard]] bool is_ancestor(Entity ancestor, Entity entity) const;

    /// Moves an entity, with everything below it, to the end of the new parent's
    /// children. The default handle moves it to the top level. Fails, without changing
    /// anything, if the entity would end up below itself, or if KeepWorld is impossible
    /// because a parent is scaled to zero. Under a parent that is both rotated and
    /// unevenly scaled, KeepWorld keeps the position but may have to change the shape.
    [[nodiscard]] Status set_parent(Entity entity, Entity new_parent, ReparentMode mode);

    /// Visits each entity with its world matrix. Parents come before their children,
    /// siblings in order. The hierarchy must not change during this.
    void visit(const std::function<void(Entity, const Mat4& world)>& visitor) const;

  private:
    struct Data {
        EntityId id;
        std::string name;
        Transform local;
        std::optional<ShapeComponent> shape;
        Entity parent;
        std::vector<Entity> children;
    };

    [[nodiscard]] const Data& get(Entity entity) const;
    [[nodiscard]] Data& get(Entity entity);
    [[nodiscard]] std::vector<Entity>& siblings(Entity parent);

    HandlePool<Data, EntityTag> entities_;
    std::unordered_map<EntityId, Entity, EntityIdHash> by_id_;
    std::vector<Entity> top_level_;
};

} // namespace nf::scene
