// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/skin.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>

namespace nf::scene {
namespace {

struct NewBone {
    std::string name;
    int parent; ///< In the list. -1 for none.
    Vec3 from;
    Vec3 to;
};

/// A bone points along its Y axis. Its Z axis looks forward if possible, so that knees and
/// elbows turn around X.
Quat along(Vec3 way) {
    const Vec3 y = normalise(way);
    const Vec3 forward = std::abs(y.z) < 0.9F ? Vec3{0.0F, 0.0F, 1.0F} : Vec3{0.0F, 1.0F, 0.0F};
    const Vec3 x = normalise(cross(y, forward));
    return quat_from_axes(x, y, cross(x, y));
}

void require(const Status& status) { NF_VERIFY(status.ok(), "a ready-made skeleton is valid"); }

Scene build(const std::vector<NewBone>& bones, Vec3 scale) {
    Scene scene;
    const Entity root = scene.create("Skeleton");
    const auto undo = [](float s) { return std::abs(s) > 1e-6F ? 1.0F / std::abs(s) : 1.0F; };
    Transform unscaled;
    unscaled.scale = {undo(scale.x), undo(scale.y), undo(scale.z)};
    require(scene.set_local(root, unscaled));
    std::vector<Entity> made;
    std::vector<Transform> places;
    for (const NewBone& bone : bones) {
        const float size = length(bone.to - bone.from);
        const Transform place{bone.from, size > 0.0F ? along(bone.to - bone.from) : Quat{}};
        const bool child = bone.parent >= 0;
        const auto parent = static_cast<std::size_t>(std::max(bone.parent, 0));
        const Entity entity = scene.create(bone.name, child ? made[parent] : root);
        Transform local = place;
        if (child) {
            const Quat r = places[parent].rotation;
            const Quat back{-r.x, -r.y, -r.z, r.w};
            local.position =
                transform_direction(rotation(back), place.position - places[parent].position);
            local.rotation = normalise(back * place.rotation);
        }
        require(scene.set_local(entity, local));
        Components components;
        components.bone = BoneComponent{std::clamp(size, min_bone_length, max_bone_length)};
        require(scene.set_components(entity, components));
        made.push_back(entity);
        places.push_back(place);
    }
    return scene;
}

/// The middle of all points for which something is true.
template <typename Condition>
std::optional<Vec3> middle_of(const std::vector<Vec3>& points, Condition wanted) {
    Vec3 sum;
    float count = 0.0F;
    for (const Vec3 p : points) {
        if (wanted(p)) {
            sum = sum + p;
            count += 1.0F;
        }
    }
    return count > 0.0F ? std::optional(sum * (1.0F / count)) : std::nullopt;
}

std::vector<NewBone> human(const std::vector<Vec3>& points, Vec3 low, Vec3 high) {
    const float tall = high.y - low.y;
    const float middle = (low.x + high.x) * 0.5F;
    const float half = (high.x - low.x) * 0.5F;
    // The body, without hands or feet that stick out to the front or back.
    const float depth =
        middle_of(points,
                  [&](Vec3 p) {
                      return std::abs(p.x - middle) < 0.15F * tall && p.y > low.y + 0.5F * tall;
                  })
            .value_or((low + high) * 0.5F)
            .z;
    const auto at = [&](float x, float y, float z = 0.0F) {
        return Vec3{middle + x * tall, low.y + y * tall, depth + z * tall};
    };
    std::vector<NewBone> bones{{"Hips", -1, at(0.0F, 0.52F), at(0.0F, 0.58F)},
                               {"Spine", 0, at(0.0F, 0.58F), at(0.0F, 0.68F)},
                               {"Chest", 1, at(0.0F, 0.68F), at(0.0F, 0.82F)},
                               {"Neck", 2, at(0.0F, 0.82F), at(0.0F, 0.87F)},
                               {"Head", 3, at(0.0F, 0.87F), at(0.0F, 1.0F)}};
    for (const float side : {1.0F, -1.0F}) {
        const std::string end = side > 0.0F ? ".L" : ".R";
        const auto sideways = [&](Vec3 p) { return (p.x - middle) * side; };
        // Where the model has its hand and foot, whether its arms hang or are spread.
        const Vec3 tip = middle_of(points, [&](Vec3 p) {
                             return sideways(p) > 0.94F * half;
                         }).value_or(at(side * 0.45F, 0.8F));
        const Vec3 shoulder = at(side * std::min(0.11F, 0.55F * half / tall), 0.805F);
        const Vec3 arm = tip - shoulder;
        const Vec3 elbow = shoulder + arm * 0.45F - Vec3{0.0F, 0.0F, 0.006F * tall};
        const Vec3 wrist = shoulder + arm * 0.82F;
        const auto first = static_cast<int>(bones.size());
        bones.push_back({"Shoulder" + end, 2, at(side * 0.02F, 0.8F), shoulder});
        bones.push_back({"Upper arm" + end, first, shoulder, elbow});
        bones.push_back({"Lower arm" + end, first + 1, elbow, wrist});
        bones.push_back({"Hand" + end, first + 2, wrist, tip});
        const Vec3 sole = middle_of(points, [&](Vec3 p) {
                              return sideways(p) > 0.005F * tall && p.y < low.y + 0.04F * tall;
                          }).value_or(at(side * 0.06F, 0.0F));
        const float out = sideways(sole);
        const Vec3 hip = at(side * std::min(0.055F, out / tall), 0.5F);
        const Vec3 ankle{sole.x, low.y + 0.05F * tall, depth - 0.005F * tall};
        const Vec3 knee = (hip + ankle) * 0.5F + Vec3{0.0F, 0.01F * tall, 0.006F * tall};
        bones.push_back({"Upper leg" + end, 0, hip, knee});
        bones.push_back({"Lower leg" + end, first + 4, knee, ankle});
        bones.push_back({"Foot" + end,
                         first + 5,
                         ankle,
                         {sole.x, low.y + 0.015F * tall, ankle.z + 0.09F * tall}});
    }
    return bones;
}

std::vector<NewBone> animal(const std::vector<Vec3>& points, Vec3 low, Vec3 high) {
    // The body lies along Z, or along X if it is longer that way. The head is at the + end.
    const Vec3 size = high - low;
    const bool turned = size.x > size.z;
    const float long_side = turned ? size.x : size.z;
    const float wide = turned ? size.z : size.x;
    const Vec3 centre = (low + high) * 0.5F;
    const auto at = [&](float forward, float y, float side) {
        const float f = forward * long_side * 0.5F;
        const float s = side * wide * 0.5F;
        return turned ? Vec3{centre.x + f, low.y + y * size.y, centre.z - s}
                      : Vec3{centre.x + s, low.y + y * size.y, centre.z + f};
    };
    std::vector<NewBone> bones{{"Hips", -1, at(-0.55F, 0.66F, 0.0F), at(-0.2F, 0.68F, 0.0F)},
                               {"Spine", 0, at(-0.2F, 0.68F, 0.0F), at(0.15F, 0.68F, 0.0F)},
                               {"Chest", 1, at(0.15F, 0.68F, 0.0F), at(0.5F, 0.7F, 0.0F)},
                               {"Neck", 2, at(0.5F, 0.7F, 0.0F), at(0.7F, 0.85F, 0.0F)},
                               {"Head", 3, at(0.7F, 0.85F, 0.0F), at(1.0F, 0.85F, 0.0F)},
                               {"Tail", 0, at(-0.55F, 0.66F, 0.0F), at(-1.0F, 0.62F, 0.0F)}};
    for (const bool front : {true, false}) {
        for (const float side : {1.0F, -1.0F}) {
            const float guess = front ? 0.45F : -0.5F;
            const auto forward = [&](Vec3 p) { return turned ? p.x - centre.x : p.z - centre.z; };
            const auto left = [&](Vec3 p) { return turned ? centre.z - p.z : p.x - centre.x; };
            const Vec3 paw = middle_of(points, [&](Vec3 p) {
                                 return p.y < low.y + 0.08F * size.y &&
                                        (forward(p) > 0.0F) == front && left(p) * side > 0.0F;
                             }).value_or(at(guess, 0.0F, side * 0.6F));
            const Vec3 top{paw.x, low.y + 0.58F * size.y, paw.z};
            const Vec3 joint = (top + paw) * 0.5F;
            const std::string name =
                std::string(front ? "Front" : "Back") + " %s leg" + (side > 0.0F ? ".L" : ".R");
            const auto named = [&](const char* part) {
                std::string result = name;
                return result.replace(result.find("%s"), 2, part);
            };
            const auto first = static_cast<int>(bones.size());
            bones.push_back({named("upper"), front ? 2 : 0, top, joint});
            bones.push_back({named("lower"), first, joint, paw});
        }
    }
    return bones;
}

std::vector<NewBone> chain(Vec3 low, Vec3 high, int links) {
    const Vec3 size = high - low;
    const Vec3 centre = (low + high) * 0.5F;
    Vec3 from = centre;
    Vec3 to = centre;
    if (size.y >= size.x && size.y >= size.z) {
        from.y = low.y;
        to.y = high.y;
    } else if (size.x >= size.z) {
        from.x = low.x;
        to.x = high.x;
    } else {
        from.z = low.z;
        to.z = high.z;
    }
    std::vector<NewBone> bones;
    for (int i = 0; i < links; ++i) {
        const auto place = [&](int k) {
            return from + (to - from) * (static_cast<float>(k) / static_cast<float>(links));
        };
        bones.push_back(
            {links == 1 ? "Bone" : std::format("Bone {}", i + 1), i - 1, place(i), place(i + 1)});
    }
    return bones;
}

} // namespace

Mat4 matrix_between(const Scene& scene, Entity from, Entity to) {
    // Without the world in between if possible, since that only adds rounding.
    Mat4 way;
    for (Entity e = from; e != Entity{}; e = scene.parent(e)) {
        if (e == to) {
            return way;
        }
        way = scene.local(e).matrix() * way;
    }
    const auto inverse = affine_inverse(scene.world_matrix(to));
    return inverse ? *inverse * way : Mat4{};
}

std::vector<Entity> bones_below(const Scene& scene, Entity object) {
    std::vector<Entity> bones;
    std::vector<Entity> pending{object};
    while (!pending.empty()) {
        const Entity entity = pending.back();
        pending.pop_back();
        if (entity != object && scene.components(entity).bone) {
            bones.push_back(entity);
        }
        if (entity != object && scene.components(entity).skin) {
            continue; // Has bones of its own, like a snake that somebody holds.
        }
        const auto children = scene.children(entity);
        pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    return bones;
}

Entity owner_of(const Scene& scene, Entity bone) {
    const auto shows = [&](Entity entity) {
        const Components& components = scene.components(entity);
        return components.skin || components.shape || components.model;
    };
    if (!scene.components(bone).bone) {
        // The root of a skeleton shows nothing itself, and has bones right below it.
        const bool root = !shows(bone) && std::ranges::any_of(scene.children(bone), [&](Entity e) {
            return scene.components(e).bone.has_value();
        });
        const Entity parent = scene.parent(bone);
        return root && parent != Entity{} && shows(parent) ? parent : bone;
    }
    Entity top = bone;
    for (Entity e = bone; e != Entity{}; e = scene.parent(e)) {
        top = e;
        if (!scene.components(e).bone && shows(e)) {
            return e;
        }
    }
    return top;
}

std::vector<Mat4> pose_of(const Scene& scene, Entity object) {
    const auto& skin = scene.components(object).skin;
    std::vector<Mat4> pose;
    if (!skin || !skin->bend || !skin->weights) {
        return pose;
    }
    const auto inverse = affine_inverse(scene.world_matrix(object));
    for (const SkinComponent::Bone& bone : skin->bones) {
        Mat4& matrix = pose.emplace_back();
        const Entity entity = scene.find(bone.bone);
        const auto from_rest = affine_inverse(bone.rest);
        if (entity != Entity{} && from_rest && inverse) {
            matrix = matrix_between(scene, entity, object) * *from_rest;
        }
    }
    return pose;
}

geometry::BoneLine bone_line(const Scene& scene, Entity object, Entity bone) {
    const Mat4 place = matrix_between(scene, bone, object);
    const auto& component = scene.components(bone).bone;
    return {transform_point(place, {}),
            transform_point(place, {0.0F, component ? component->length : 0.0F, 0.0F})};
}

std::vector<Vec3> bent_points(const Scene& scene, Entity object, const geometry::Surface& surface) {
    std::vector<Vec3> points = surface.points;
    const std::vector<Mat4> pose = pose_of(scene, object);
    if (pose.empty() || scene.components(object).skin->weights->size() != points.size()) {
        return points;
    }
    const auto& weights = *scene.components(object).skin->weights;
    for (std::size_t i = 0; i < points.size(); ++i) {
        points[i] = transform_point(geometry::bend_matrix(weights[i], pose), points[i]);
    }
    return points;
}

SkinnedMesh skinned_mesh_of(const ShapeComponent& shape,
                            const std::vector<geometry::PointWeights>& weights) {
    SkinnedMesh result;
    if (!shape.mesh || weights.size() != shape.mesh->points.size()) {
        return result;
    }
    std::vector<std::uint32_t> origins;
    std::vector<geometry::PointWeights> fine;
    if (shape.rounding > 0) {
        result.mesh =
            geometry::to_mesh_data(geometry::rounded(*shape.mesh, shape.rounding), true, &origins);
        fine = geometry::rounded_weights(*shape.mesh, weights, shape.rounding);
    } else {
        result.mesh = geometry::to_mesh_data(*shape.mesh, shape.smooth, &origins);
    }
    result.weights.reserve(origins.size());
    for (const std::uint32_t point : origins) {
        result.weights.push_back(shape.rounding > 0 ? fine[point] : weights[point]);
    }
    return result;
}

Scene make_skeleton(Skeleton kind, const geometry::Surface& surface, Vec3 scale, int links) {
    std::vector<Vec3> points;
    points.reserve(surface.points.size());
    Vec3 low{-0.5F, 0.0F, -0.5F};
    Vec3 high{0.5F, 1.0F, 0.5F};
    for (const Vec3 p : surface.points) {
        const Vec3 q{p.x * std::abs(scale.x), p.y * std::abs(scale.y), p.z * std::abs(scale.z)};
        low = points.empty()
                  ? q
                  : Vec3{std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
        high = points.empty()
                   ? q
                   : Vec3{std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        points.push_back(q);
    }
    // Flat things still need bones with a length.
    const float least = std::max(length(high - low) * 0.01F, 0.001F);
    high = {std::max(high.x, low.x + least), std::max(high.y, low.y + least),
            std::max(high.z, low.z + least)};
    switch (kind) {
    case Skeleton::Human:
        return build(human(points, low, high), scale);
    case Skeleton::Animal:
        return build(animal(points, low, high), scale);
    case Skeleton::Chain:
        break;
    }
    return build(chain(low, high, std::clamp(links, 1, 32)), scale);
}

} // namespace nf::scene
