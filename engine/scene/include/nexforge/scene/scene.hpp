// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/geometry/poly_mesh.hpp"
#include "nexforge/geometry/skin.hpp"
#include "nexforge/scene/animation.hpp"
#include "nexforge/scene/entity_id.hpp"
#include "nexforge/scene/transform.hpp"

#include <functional>
#include <memory>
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

/// Built-in shapes, all about one metre in size, and Custom for one that was modeled.
enum class Shape { Cube, Sphere, Plane, Custom };

/// A modeled mesh, which never changes: tools make new ones. So copies are cheap, also in the
/// history for undo.
class MeshRef {
  public:
    MeshRef() = default;
    explicit MeshRef(geometry::PolyMesh mesh)
        : mesh_(std::make_shared<const geometry::PolyMesh>(std::move(mesh))) {}

    [[nodiscard]] explicit operator bool() const { return mesh_ != nullptr; }
    [[nodiscard]] const geometry::PolyMesh& operator*() const { return *mesh_; }
    [[nodiscard]] const geometry::PolyMesh* operator->() const { return mesh_.get(); }
    [[nodiscard]] const geometry::PolyMesh* get() const { return mesh_.get(); }

    /// Whether the contents are the same.
    friend bool operator==(const MeshRef& a, const MeshRef& b) {
        return a.mesh_ == b.mesh_ || (a.mesh_ && b.mesh_ && *a.mesh_ == *b.mesh_);
    }

  private:
    std::shared_ptr<const geometry::PolyMesh> mesh_;
};

inline constexpr int max_rounding = 4;
/// More faces than this are refused, since every computer would stall.
inline constexpr std::size_t max_rounded_faces = 1'000'000;

/// Shows a built-in or modeled shape.
struct ShapeComponent {
    Shape shape = Shape::Cube;
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light.
    float metallic = 0.0F;         ///< From 0 to 1.
    float roughness = 0.6F;        ///< From 0 to 1.
    float glow = 0.0F;             ///< How much light of its own colour it gives off.
    // --- Only for Shape::Custom.
    MeshRef mesh = {};
    bool smooth = false; ///< Edges look round, unless they are sharp.
    /// How often the shape is made rounder and finer when it is drawn, from 0 to 4.
    int rounding = 0;
    // --- For all shapes.
    /// Made of nodes, from a file. Then colour is the only number above that it can use.
    std::optional<AssetId> material = {};

    friend bool operator==(const ShapeComponent&, const ShapeComponent&) = default;
};

struct LightComponent {
    enum class Type {
        Directional, ///< Like the sun: shines along the entity's -Z axis, everywhere.
        Point,       ///< Shines from the entity to all sides.
        Moon,        ///< Like Directional, but a sky shows it as the moon.
    } type = Type::Directional;
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Linear light.
    /// At 1, a white surface facing the light looks white. For a point light this is at a
    /// distance of one metre.
    float strength = 1.0F;
    /// Things throw shadows. Only the strongest light that is not a point can do this.
    bool shadows = true;

    friend bool operator==(const LightComponent&, const LightComponent&) = default;
};

/// Air. Its colour follows from where the first directional light and the first moon are.
struct SkyComponent {
    float brightness = 1.0F;
    float stars = 1.0F; ///< Their brightness at night.

    friend bool operator==(const SkyComponent&, const SkyComponent&) = default;
};

/// A layer of clouds. Only shows together with a sky.
struct CloudsComponent {
    float coverage = 0.4F; ///< From 0, a clear sky, to 1, covered.
    float density = 1.0F;
    float height = 1500.0F; ///< In metres, like the thickness.
    float thickness = 1800.0F;
    float wind = 20.0F; ///< In metres per second.
    /// Where the wind blows to, in degrees: 0 is -Z and 90 is +X.
    float wind_direction = 90.0F;
    /// How dark their shadows on the ground are, from 0 to 1. Clouds are so large that all of a
    /// small scene can be in the shadow of one.
    float shadows = 0.0F;

    friend bool operator==(const CloudsComponent&, const CloudsComponent&) = default;
};

/// Mist close to the ground, everywhere.
struct FogComponent {
    Vec3 colour{1.0F, 1.0F, 1.0F}; ///< Multiplied with the light of the sky.
    float density = 0.001F;        ///< At a height of 0, per metre.
    float height = 35.0F;          ///< Where about a third of it is left, in metres.

    friend bool operator==(const FogComponent&, const FogComponent&) = default;
};

/// Particles: fire, smoke, sparks, rain and the like. Where the entity is, they begin, and its
/// +Y axis is where they fly to. Its scale changes everything in proportion.
struct ParticlesComponent {
    enum class Look { Glow, Smoke, Flame, Spark, Drop, Picture } look = Look::Glow;
    bool enabled = true;   ///< Off hides it without losing its settings.
    float rate = 40.0F;    ///< New ones per second.
    float burst = 0.0F;    ///< So many at once in the beginning. A whole number.
    float duration = 2.0F; ///< In seconds. Then it ends, or begins again.
    float delay = 0.0F;    ///< Before anything happens.
    bool repeat = true;
    float lifetime = 1.5F;
    /// The spreads say how much particles differ from each other, from 0 to 1.
    float lifetime_spread = 0.3F;

    Vec3 area{0.2F, 0.2F, 0.2F}; ///< The size of the box in which they begin.
    float angle = 20.0F;         ///< Half of the cone that they fly in, in degrees.
    float speed = 1.0F;
    float speed_spread = 0.3F;
    float gravity = 0.0F; ///< In metres per second squared. Below 0, they rise.
    float drag = 0.0F;    ///< How strongly the air slows them down, per second.
    float turbulence = 0.0F;
    float orbit = 0.0F;  ///< Around +Y, in degrees per second.
    bool ground = false; ///< They land at a height of 0.

    float size_start = 0.15F;
    float size_end = 0.05F;
    float size_spread = 0.3F;
    float stretch = 0.0F;                ///< Makes them as long as their way in so many seconds.
    Vec3 colour_start{1.0F, 0.8F, 0.4F}; ///< Linear light.
    Vec3 colour_middle{1.0F, 0.5F, 0.2F};
    Vec3 colour_end{0.8F, 0.2F, 0.1F};
    float opacity = 1.0F;
    float glow = 1.0F;              ///< How much light of their colour they give off.
    float additive = 1.0F;          ///< 0 covers what is behind, 1 only adds light.
    float spin = 0.0F;              ///< At most, in degrees per second.
    std::optional<AssetId> picture; ///< For Look::Picture.
    /// The picture can be a sheet of several, which are shown one after the other.
    float columns = 1.0F;
    float rows = 1.0F;

    friend bool operator==(const ParticlesComponent&, const ParticlesComponent&) = default;
};

/// A pool, a lake or the sea. The surface is where the entity is, and its scale is the size in
/// metres: X and Z along the surface, Y down to the bottom. Water is always level.
struct WaterComponent {
    bool endless = false;             ///< Reaches the horizon on all sides, like the sea.
    float wave_height = 0.3F;         ///< From trough to crest of the larger waves, in metres.
    float wave_length = 8.0F;         ///< From crest to crest, in metres.
    float wave_direction = 30.0F;     ///< In degrees, where they go: 0 to -Z, 90 to +X.
    float wave_speed = 1.0F;          ///< 1 is as fast as in nature.
    Vec3 colour{0.01F, 0.09F, 0.13F}; ///< Of deep water. Linear light.
    float clarity = 5.0F;             ///< After so many metres, about a third of the light is left.
    float foam = 0.5F;                ///< On crests and where things touch the water, from 0 to 1.
    bool ripples = true;     ///< While playing, things that move in the water make ripples.
    float density = 1000.0F; ///< In kilograms per cubic metre. What is lighter floats.

    friend bool operator==(const WaterComponent&, const WaterComponent&) = default;
};

/// Shows an imported model.
struct ModelComponent {
    AssetId model;
    std::optional<AssetId> material = {}; ///< Instead of all materials that it brings along.

    friend bool operator==(const ModelComponent&, const ModelComponent&) = default;
};

/// Makes an entity solid while the scene is played, in the form of its shape and model.
struct BodyComponent {
    enum class Type {
        Fixed,  ///< Stays where it is. Others collide with it.
        Moving, ///< Falls, and is pushed around.
    } type = Type::Fixed;
    float mass = 1.0F;     ///< In kilograms. Only matters when moving.
    float friction = 0.5F; ///< 0 is ice, 1 is rubber.
    float bounce = 0.0F;   ///< 0 stays down, 1 bounces back as high.

    friend bool operator==(const BodyComponent&, const BodyComponent&) = default;
};

/// Lengths of bones, in metres.
inline constexpr float min_bone_length = 0.0001F;
inline constexpr float max_bone_length = 10000.0F;

/// Part of a skeleton. It begins where the entity is and goes along its +Y axis.
struct BoneComponent {
    float length = 0.3F;

    friend bool operator==(const BoneComponent&, const BoneComponent&) = default;
};

/// Weights that never change: painting makes new ones. Cheap to copy, like MeshRef.
class WeightsRef {
  public:
    WeightsRef() = default;
    explicit WeightsRef(std::vector<geometry::PointWeights> weights)
        : weights_(
              std::make_shared<const std::vector<geometry::PointWeights>>(std::move(weights))) {}

    [[nodiscard]] explicit operator bool() const { return weights_ != nullptr; }
    [[nodiscard]] const std::vector<geometry::PointWeights>& operator*() const { return *weights_; }
    [[nodiscard]] const std::vector<geometry::PointWeights>* operator->() const {
        return weights_.get();
    }
    [[nodiscard]] const std::vector<geometry::PointWeights>* get() const { return weights_.get(); }

    /// Whether the contents are the same.
    friend bool operator==(const WeightsRef& a, const WeightsRef& b) {
        return a.weights_ == b.weights_ || (a.weights_ && b.weights_ && *a.weights_ == *b.weights_);
    }

  private:
    std::shared_ptr<const std::vector<geometry::PointWeights>> weights_;
};

/// Bones bend the shape or model of an entity.
struct SkinComponent {
    struct Bone {
        EntityId bone;
        Mat4 rest; ///< From the bone to this entity, where the bone does not change anything.

        friend bool operator==(const Bone&, const Bone&) = default;
    };
    std::vector<Bone> bones;
    /// One for each point of a modeled shape, or for each vertex of a model, part after part.
    /// Any other number is ignored.
    WeightsRef weights = {};
    bool bend = true; ///< Off shows it at rest, for example while its bones are being placed.

    friend bool operator==(const SkinComponent&, const SkinComponent&) = default;
};

/// What an entity is, apart from its name and place.
struct Components {
    std::optional<ShapeComponent> shape;
    std::optional<LightComponent> light;
    std::optional<ModelComponent> model;
    std::optional<BodyComponent> body;
    std::optional<AnimationComponent> animation;
    std::optional<SkyComponent> sky;
    std::optional<CloudsComponent> clouds;
    std::optional<FogComponent> fog;
    std::optional<ParticlesComponent> particles;
    std::optional<BoneComponent> bone;
    std::optional<SkinComponent> skin;
    std::optional<WaterComponent> water;

    /// Fails if a number is not finite or out of its range, or an ID is not valid.
    [[nodiscard]] Status check() const;

    friend bool operator==(const Components&, const Components&) = default;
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

    [[nodiscard]] const Components& components(Entity entity) const {
        return get(entity).components;
    }
    /// Fails, without changing anything, when they do not pass Components::check().
    [[nodiscard]] Status set_components(Entity entity, const Components& components);
    [[nodiscard]] const std::optional<ShapeComponent>& shape(Entity entity) const {
        return get(entity).components.shape;
    }
    /// Changes only the shape. Fails like set_components().
    [[nodiscard]] Status set_shape(Entity entity, std::optional<ShapeComponent> shape);

    [[nodiscard]] const Timeline& timeline() const { return timeline_; }
    /// Fails, without changing anything, if the length is not from 0.1 s to max_time.
    [[nodiscard]] Status set_timeline(const Timeline& timeline);
    /// Moves all animated entities to where they are at this time.
    void animate(float time);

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
        Components components;
        Entity parent;
        std::vector<Entity> children;
    };

    [[nodiscard]] const Data& get(Entity entity) const;
    [[nodiscard]] Data& get(Entity entity);
    [[nodiscard]] std::vector<Entity>& siblings(Entity parent);

    HandlePool<Data, EntityTag> entities_;
    std::unordered_map<EntityId, Entity, EntityIdHash> by_id_;
    std::vector<Entity> top_level_;
    Timeline timeline_;
};

} // namespace nf::scene
