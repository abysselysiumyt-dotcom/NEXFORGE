// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_physics/scene_player.hpp"

#include "nexforge/geometry/primitives.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <unordered_map>

namespace nf {
namespace {

using physics::Collider;
using scene::Entity;

/// Planes are solid below their surface, since fast things could pass through nothing.
constexpr float plane_thickness = 0.1F;
/// A model with more parts becomes one hull when it moves.
constexpr std::size_t max_hulls = 64;

Mat4 matrix(const physics::Pose& pose) {
    return translation(pose.position) * rotation(pose.rotation);
}

Vec3 absolute(Vec3 v) { return {std::abs(v.x), std::abs(v.y), std::abs(v.z)}; }

/// Whether the matrix is only made of a transform, without shear.
bool same(const Mat4& a, const Mat4& b) {
    for (std::size_t i = 0; i < a.elements.size(); ++i) {
        if (std::abs(a.elements.at(i) - b.elements.at(i)) > 1e-3F) {
            return false;
        }
    }
    return true;
}

void add_points(Collider& collider, const geometry::MeshData& mesh, const Mat4& placement) {
    const auto first = static_cast<std::uint32_t>(collider.points.size());
    for (const geometry::Vertex& vertex : mesh.vertices) {
        collider.points.push_back(transform_point(placement, vertex.position));
    }
    const bool mirrored = determinant3(placement) < 0.0F;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const std::uint32_t a = first + mesh.indices[i];
        const std::uint32_t b = first + mesh.indices[i + 1];
        const std::uint32_t c = first + mesh.indices[i + 2];
        collider.indices.insert(collider.indices.end(), {a, mirrored ? c : b, mirrored ? b : c});
    }
}

/// `placement` is from the entity to the body.
Collider collider_of(scene::Shape shape, const Mat4& placement) {
    const auto parts = scene::decompose(placement);
    const bool simple = parts && same(parts->matrix(), placement);
    Collider collider;
    if (simple) {
        const Vec3 size = absolute(parts->scale);
        collider.pose = {parts->position, parts->rotation};
        if (shape == scene::Shape::Cube) {
            collider.half_size = size * 0.5F;
            return collider;
        }
        const float largest = std::max({size.x, size.y, size.z});
        if (shape == scene::Shape::Sphere && std::min({size.x, size.y, size.z}) > largest * 0.99F) {
            collider.type = Collider::Type::Sphere;
            collider.radius = largest * 0.5F;
            return collider;
        }
        if (shape == scene::Shape::Plane) {
            const float side = parts->scale.y < 0.0F ? 1.0F : -1.0F;
            collider.half_size = {size.x * 0.5F, plane_thickness * 0.5F, size.z * 0.5F};
            collider.pose.position =
                parts->position + transform_direction(rotation(parts->rotation),
                                                      {0.0F, side * plane_thickness * 0.5F, 0.0F});
            return collider;
        }
    }
    collider.pose = {};
    collider.type = Collider::Type::Hull;
    add_points(collider,
               shape == scene::Shape::Cube     ? geometry::make_cube()
               : shape == scene::Shape::Sphere ? geometry::make_sphere(0.5F, 24, 12)
                                               : geometry::make_plane(),
               placement);
    return collider;
}

void add_model(std::vector<Collider>& colliders, const model::Model& model, const Mat4& placement,
               bool moving) {
    const bool together = !moving || model.parts.size() > max_hulls;
    std::optional<Collider> collider;
    for (const model::Part& part : model.parts) {
        if (!collider) {
            collider.emplace().type = moving ? Collider::Type::Hull : Collider::Type::Mesh;
        }
        add_points(*collider, model.meshes[part.mesh], placement * part.transform);
        if (!together) {
            colliders.push_back(*std::exchange(collider, std::nullopt));
        }
    }
    if (collider) {
        colliders.push_back(std::move(*collider));
    }
}

physics::Pose between(const physics::Pose& a, const physics::Pose& b, float t) {
    // The short way round: q and -q are the same rotation.
    const Quat p = a.rotation;
    const Quat q = b.rotation;
    const float sign = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w < 0.0F ? -t : t;
    const float s = 1.0F - t;
    return {a.position * s + b.position * t,
            normalise(Quat{p.x * s + q.x * sign, p.y * s + q.y * sign, p.z * s + q.z * sign,
                           p.w * s + q.w * sign})};
}

} // namespace

/// A body that is being put together from several entities.
struct ScenePlayer::Plan {
    Entity entity;
    physics::BodyDesc desc;
    Vec3 scale;
    Mat4 to_body; ///< From the world.
};

Result<std::unique_ptr<ScenePlayer>> ScenePlayer::create(const scene::Scene& scene,
                                                         const ModelFinder& models) {
    auto world = physics::World::create();
    if (!world) {
        return world.error();
    }
    std::unique_ptr<ScenePlayer> player(new ScenePlayer(scene, std::move(world).value()));
    NF_RETURN_IF_ERROR(player->build(models));
    return player;
}

Status ScenePlayer::build(const ModelFinder& models) {
    std::vector<Plan> plans;
    /// The moving body that an entity belongs to, for those that have one.
    std::unordered_map<std::uint64_t, std::size_t> owners;
    const auto key = [](Entity e) { return (std::uint64_t{e.index} << 32U) | e.generation; };

    scene_.visit([&](Entity entity, const Mat4& world) {
        const scene::Components& components = scene_.components(entity);
        const auto owner = owners.find(key(scene_.parent(entity)));
        std::optional<std::size_t> plan;
        if (owner != owners.end()) {
            plan = owner->second;
        }
        const auto& body = components.body;
        if (body && (body->type == scene::BodyComponent::Type::Moving || !plan)) {
            // Entities at the top level keep exactly their numbers, however strange.
            const auto place = scene_.parent(entity) == Entity{}
                                   ? std::optional(scene_.local(entity))
                                   : scene::decompose(world);
            if (!place) {
                warnings_.push_back(std::format("'{}' is not solid, because it is scaled to zero",
                                                scene_.name(entity)));
                return;
            }
            const physics::Pose pose{place->position, normalise(place->rotation)};
            const bool moving = body->type == scene::BodyComponent::Type::Moving;
            plan = plans.size();
            plans.push_back({entity,
                             {moving, pose, {}, body->mass, body->friction, body->bounce},
                             place->scale,
                             affine_inverse(matrix(pose)).value_or(Mat4{})});
        }
        if (plan && plans[*plan].desc.moving) {
            owners.emplace(key(entity), *plan);
        }
        if (!body) {
            return;
        }
        Plan& target = plans[*plan];
        const Mat4 placement = target.to_body * world;
        if (components.shape) {
            target.desc.colliders.push_back(collider_of(components.shape->shape, placement));
        }
        if (components.model) {
            if (const model::Model* model = models ? models(components.model->model) : nullptr) {
                add_model(target.desc.colliders, *model, placement, target.desc.moving);
            }
        }
    });

    for (Plan& plan : plans) {
        const std::string& name = scene_.name(plan.entity);
        if (plan.desc.colliders.empty()) {
            warnings_.push_back(
                std::format("'{}' has physics, but no shape or model to be solid with", name));
            continue;
        }
        const auto body = world_->add(plan.desc);
        if (!body) {
            warnings_.push_back(std::format("'{}' is not solid: {}", name, body.error().message));
            continue;
        }
        if (plan.desc.moving) {
            moving_.push_back(
                {plan.entity, body.value(), plan.scale, plan.desc.pose, plan.desc.pose});
        }
    }
    return {};
}

void ScenePlayer::simulate() {
    world_->step(step_seconds);
    ++steps_;
    for (Moving& moving : moving_) {
        moving.before = moving.now;
        moving.now = world_->pose(moving.body);
    }
}

void ScenePlayer::advance(float seconds) {
    // After a long pause, do not try to catch up. That would take even longer.
    constexpr float longest = 0.1F;
    left_over_ += std::clamp(seconds, 0.0F, longest);
    while (left_over_ >= step_seconds) {
        left_over_ -= step_seconds;
        simulate();
    }
    show(left_over_ / step_seconds);
}

void ScenePlayer::step() {
    simulate();
    left_over_ = 0.0F;
    show(1.0F);
}

void ScenePlayer::show(float fraction) {
    for (const Moving& moving : moving_) {
        const physics::Pose pose = between(moving.before, moving.now, fraction);
        scene::Transform local{pose.position, pose.rotation, moving.scale};
        if (const Entity parent = scene_.parent(moving.entity); parent != Entity{}) {
            // Parents come first, so theirs is up to date.
            const auto to_parent = affine_inverse(scene_.world_matrix(parent));
            const auto inner =
                to_parent ? scene::decompose(*to_parent * local.matrix()) : std::nullopt;
            if (!inner) {
                continue;
            }
            local = *inner;
        }
        (void)scene_.set_local(moving.entity, local); // Fails only far outside of the world.
    }
}

} // namespace nf
