// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <vector>

// Skeletons: bones are entities below the object that they bend.
namespace nf::scene {

/// From the space of an entity to that of another.
[[nodiscard]] Mat4 matrix_between(const Scene& scene, Entity from, Entity to);

/// All entities with a bone below this one. Parents come before their children.
[[nodiscard]] std::vector<Entity> bones_below(const Scene& scene, Entity object);
/// The object that a bone belongs to: the nearest one above it that is not part of a skeleton.
/// The same entity if that is no bone.
[[nodiscard]] Entity owner_of(const Scene& scene, Entity bone);

/// How far each bone of an object moves its points right now, in the space of the object. Empty
/// if it has no skin, or if that is at rest. Bones that are gone do not move.
[[nodiscard]] std::vector<Mat4> pose_of(const Scene& scene, Entity object);

/// Both ends of a bone, in the space of an object.
[[nodiscard]] geometry::BoneLine bone_line(const Scene& scene, Entity object, Entity bone);

/// Where the points of an object's surface are now, in its own space.
[[nodiscard]] std::vector<Vec3> bent_points(const Scene& scene, Entity object,
                                            const geometry::Surface& surface);

/// A mesh with weights for each of its vertices.
struct SkinnedMesh {
    geometry::MeshData mesh;
    std::vector<geometry::PointWeights> weights;
};
/// Like mesh_of(), for a modeled shape with one weight for each of its points.
[[nodiscard]] SkinnedMesh skinned_mesh_of(const ShapeComponent& shape,
                                          const std::vector<geometry::PointWeights>& weights);

enum class Skeleton { Human, Animal, Chain };
/// Makes a skeleton that fits a surface, as the only entity at the top of a scene. Hang it below
/// the object whose surface it is. `scale` is the size of that object in the world: the bones are
/// not stretched with it, or else turning them would bend the object in a strange way. A person
/// should look along +Z. `links` is for a chain, which goes along the longest side.
[[nodiscard]] Scene make_skeleton(Skeleton kind, const geometry::Surface& surface, Vec3 scale,
                                  int links = 4);

} // namespace nf::scene
