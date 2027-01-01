// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/scene.hpp"

#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/water.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace nf::scene {

const Scene::Data& Scene::get(Entity entity) const {
    const Data* data = entities_.find(entity);
    NF_VERIFY(data != nullptr, "the entity does not exist (any more)");
    return *data;
}

Scene::Data& Scene::get(Entity entity) {
    return const_cast<Data&>(std::as_const(*this).get(entity));
}

std::vector<Entity>& Scene::siblings(Entity parent) {
    return parent == Entity{} ? top_level_ : get(parent).children;
}

std::span<const Entity> Scene::children(Entity entity) const {
    return entity == Entity{} ? top_level_ : get(entity).children;
}

Entity Scene::create(std::string name, Entity parent) {
    // Running into a used ID is practically impossible, and would be an error here.
    return create_with_id(EntityId::generate(), std::move(name), parent).value();
}

Result<Entity> Scene::create_with_id(EntityId id, std::string name, Entity parent) {
    if (!id.valid()) {
        return make_error(ErrorCode::InvalidArgument, "The entity ID is not valid");
    }
    if (by_id_.contains(id)) {
        return make_error(ErrorCode::InvalidArgument, "The entity ID {} is already used",
                          id.to_string());
    }
    NF_VERIFY(parent == Entity{} || exists(parent), "the parent does not exist");
    const Entity entity = entities_.insert({id, std::move(name), {}, {}, parent, {}});
    by_id_.emplace(id, entity);
    siblings(parent).push_back(entity);
    return entity;
}

void Scene::destroy(Entity entity) {
    std::erase(siblings(get(entity).parent), entity);
    // A list instead of recursion, so that deep trees cannot overflow the stack.
    std::vector<Entity> pending{entity};
    while (!pending.empty()) {
        const Entity current = pending.back();
        pending.pop_back();
        const auto data = entities_.remove(current);
        pending.insert(pending.end(), data->children.begin(), data->children.end());
        by_id_.erase(data->id);
    }
}

Entity Scene::find(EntityId id) const {
    const auto found = by_id_.find(id);
    return found == by_id_.end() ? Entity{} : found->second;
}

Status Scene::set_local(Entity entity, const Transform& transform) {
    Data& data = get(entity);
    if (!transform.valid()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The transform for '{}' has numbers that are not finite, or a rotation "
                          "whose length is not 1",
                          data.name);
    }
    data.local = transform;
    return {};
}

namespace {

Status check_skin(const SkinComponent& skin) {
    if (skin.bones.size() > geometry::max_bones) {
        return make_error(ErrorCode::InvalidArgument, "An object can have {} bones at most",
                          geometry::max_bones);
    }
    for (const SkinComponent::Bone& bone : skin.bones) {
        const bool finite = std::ranges::all_of(bone.rest.elements,
                                                [](float number) { return std::isfinite(number); });
        if (!bone.bone.valid() || !finite || !affine_inverse(bone.rest)) {
            return make_error(ErrorCode::InvalidArgument,
                              "A bone of a skin has no valid ID or place");
        }
    }
    if (skin.weights) {
        for (const geometry::PointWeights& point : *skin.weights) {
            for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
                const float weight = point.weights.at(k);
                if (!(weight >= 0.0F && weight <= 1.0F) ||
                    (weight > 0.0F && point.bones.at(k) >= skin.bones.size())) {
                    return make_error(ErrorCode::InvalidArgument,
                                      "Weights have to be from 0 to 1, and of bones that exist");
                }
            }
            if (point.sum() > 1.001F) {
                return make_error(ErrorCode::InvalidArgument,
                                  "The weights of a point add up to more than 1");
            }
        }
    }
    return {};
}

} // namespace

Status Components::check() const {
    const auto positive = [](Vec3 v) {
        return is_finite(v) && v.x >= 0.0F && v.y >= 0.0F && v.z >= 0.0F;
    };
    const auto fraction = [](float number) { return number >= 0.0F && number <= 1.0F; };
    if (shape && !is_finite(shape->colour)) {
        return make_error(ErrorCode::InvalidArgument, "The colour has numbers that are not finite");
    }
    if (shape && (!fraction(shape->metallic) || !fraction(shape->roughness))) {
        return make_error(ErrorCode::InvalidArgument,
                          "Metallic and roughness have to be from 0 to 1");
    }
    if (shape && !(std::isfinite(shape->glow) && shape->glow >= 0.0F)) {
        return make_error(ErrorCode::InvalidArgument, "The glow cannot be negative");
    }
    if (shape && shape->shape == Shape::Custom) {
        if (!shape->mesh) {
            return make_error(ErrorCode::InvalidArgument, "The modeled shape has no mesh");
        }
        NF_RETURN_IF_ERROR(geometry::validate(*shape->mesh));
        if (shape->rounding < 0 || shape->rounding > max_rounding) {
            return make_error(ErrorCode::InvalidArgument, "The rounding has to be from 0 to {}",
                              max_rounding);
        }
        if (geometry::rounded_face_count(*shape->mesh, shape->rounding) > max_rounded_faces) {
            return make_error(ErrorCode::InvalidArgument,
                              "This shape has too many faces for so much rounding");
        }
    }
    if (light &&
        !(positive(light->colour) && std::isfinite(light->strength) && light->strength >= 0.0F)) {
        return make_error(ErrorCode::InvalidArgument,
                          "The colour and strength of a light cannot be negative");
    }
    if (model && !model->model.valid()) {
        return make_error(ErrorCode::InvalidArgument, "The model has no valid ID");
    }
    if (body && !(std::isfinite(body->mass) && body->mass >= 0.001F && body->mass <= 1.0e6F)) {
        return make_error(ErrorCode::InvalidArgument,
                          "The mass has to be from 0.001 to 1000000 kg");
    }
    if (body && (!fraction(body->friction) || !fraction(body->bounce))) {
        return make_error(ErrorCode::InvalidArgument, "Friction and bounce have to be from 0 to 1");
    }
    const auto within = [](float number, float low, float high) {
        return number >= low && number <= high;
    };
    if (sky && !(within(sky->brightness, 0.0F, 1000.0F) && within(sky->stars, 0.0F, 1000.0F))) {
        return make_error(ErrorCode::InvalidArgument,
                          "The brightness of sky and stars has to be from 0 to 1000");
    }
    if (clouds && !(fraction(clouds->coverage) && fraction(clouds->shadows) &&
                    within(clouds->density, 0.0F, 10.0F))) {
        return make_error(ErrorCode::InvalidArgument,
                          "The coverage and shadows of clouds have to be from 0 to 1, and the "
                          "density from 0 to 10");
    }
    if (clouds && !(within(clouds->height, 100.0F, 20000.0F) &&
                    within(clouds->thickness, 100.0F, 10000.0F))) {
        return make_error(ErrorCode::InvalidArgument, "Clouds have to be from 100 to 20000 m high "
                                                      "and from 100 to 10000 m thick");
    }
    if (clouds &&
        !(within(clouds->wind, 0.0F, 1000.0F) && within(clouds->wind_direction, -360.0F, 360.0F))) {
        return make_error(ErrorCode::InvalidArgument,
                          "The wind has to be from 0 to 1000 m/s, and its direction in degrees");
    }
    if (fog && !(positive(fog->colour) && within(fog->density, 0.0F, 10.0F) &&
                 within(fog->height, 0.1F, 100000.0F))) {
        return make_error(ErrorCode::InvalidArgument,
                          "Fog needs a density from 0 to 10 and a height from 0.1 to 100000 m");
    }
    if (particles) {
        for (const ParticleNumber& number : particle_numbers()) {
            if (!within((*particles).*number.value, number.low, number.high)) {
                return make_error(ErrorCode::InvalidArgument,
                                  "The {} of particles has to be from {} to {}", number.name,
                                  number.low, number.high);
            }
        }
        const Vec3 area = particles->area;
        if (!positive(particles->colour_start) || !positive(particles->colour_middle) ||
            !positive(particles->colour_end) || !within(area.x, 0.0F, 10000.0F) ||
            !within(area.y, 0.0F, 10000.0F) || !within(area.z, 0.0F, 10000.0F)) {
            return make_error(ErrorCode::InvalidArgument,
                              "The colours of particles cannot be negative, and their area has to "
                              "be from 0 to 10000 m");
        }
    }
    if (water) {
        for (const WaterNumber& number : water_numbers()) {
            if (!within((*water).*number.value, number.low, number.high)) {
                return make_error(ErrorCode::InvalidArgument,
                                  "The {} of water has to be from {} to {}", number.name,
                                  number.low, number.high);
            }
        }
        if (!positive(water->colour)) {
            return make_error(ErrorCode::InvalidArgument, "The colour of water cannot be negative");
        }
    }
    if (bone && !within(bone->length, min_bone_length, max_bone_length)) {
        return make_error(ErrorCode::InvalidArgument, "A bone has to be from {} to {} m long",
                          min_bone_length, max_bone_length);
    }
    if (skin) {
        NF_RETURN_IF_ERROR(check_skin(*skin));
    }
    return animation ? animation->check() : Status();
}

Status Scene::set_components(Entity entity, const Components& components) {
    Data& data = get(entity);
    if (const auto valid = components.check(); !valid) {
        return make_error(ErrorCode::InvalidArgument, "'{}': {}", data.name, valid.error().message);
    }
    data.components = components;
    return {};
}

Status Scene::set_shape(Entity entity, std::optional<ShapeComponent> shape) {
    Components changed = components(entity);
    changed.shape = shape;
    return set_components(entity, changed);
}

Status Scene::set_timeline(const Timeline& timeline) {
    if (!(timeline.length >= 0.1F && timeline.length <= max_time)) {
        return make_error(ErrorCode::InvalidArgument,
                          "The timeline has to be from 0.1 to {} seconds long", max_time);
    }
    timeline_ = timeline;
    return {};
}

void Scene::animate(float time) {
    for (const auto& [id, entity] : by_id_) {
        Data& data = get(entity);
        if (data.components.animation) {
            data.local = data.components.animation->sample(data.local, time);
        }
    }
}

Mat4 Scene::world_matrix(Entity entity) const {
    Mat4 world = get(entity).local.matrix();
    for (Entity p = get(entity).parent; p != Entity{}; p = get(p).parent) {
        world = get(p).local.matrix() * world;
    }
    return world;
}

bool Scene::is_ancestor(Entity ancestor, Entity entity) const {
    for (Entity p = get(entity).parent; p != Entity{}; p = get(p).parent) {
        if (p == ancestor) {
            return true;
        }
    }
    return false;
}

std::size_t Scene::sibling_index(Entity entity) const {
    const auto all = children(get(entity).parent);
    return static_cast<std::size_t>(std::ranges::find(all, entity) - all.begin());
}

void Scene::set_sibling_index(Entity entity, std::size_t index) {
    std::vector<Entity>& all = siblings(get(entity).parent);
    std::erase(all, entity);
    all.insert(all.begin() + static_cast<std::ptrdiff_t>(std::min(index, all.size())), entity);
}

Status Scene::set_parent(Entity entity, Entity new_parent, ReparentMode mode) {
    Data& data = get(entity);
    if (new_parent != Entity{} && (new_parent == entity || is_ancestor(entity, new_parent))) {
        return make_error(ErrorCode::InvalidArgument, "'{}' cannot be moved below itself",
                          data.name);
    }
    if (mode == ReparentMode::KeepWorld && new_parent != data.parent) {
        const Mat4 parent_world = new_parent == Entity{} ? Mat4{} : world_matrix(new_parent);
        const auto to_parent = affine_inverse(parent_world);
        const auto local = to_parent ? decompose(*to_parent * world_matrix(entity)) : std::nullopt;
        if (!local) {
            return make_error(ErrorCode::InvalidArgument,
                              "'{}' cannot keep its place in the world, because it or one of its "
                              "parents is scaled to zero",
                              data.name);
        }
        data.local = *local;
    }
    std::erase(siblings(data.parent), entity);
    siblings(new_parent).push_back(entity);
    data.parent = new_parent;
    return {};
}

void Scene::visit(const std::function<void(Entity, const Mat4& world)>& visitor) const {
    std::vector<std::pair<Entity, Mat4>> pending;
    // Added in reverse, because the last one added is visited first.
    for (const Entity entity : std::views::reverse(top_level_)) {
        pending.emplace_back(entity, Mat4{});
    }
    while (!pending.empty()) {
        const auto [entity, parent_world] = pending.back();
        pending.pop_back();
        const Data& data = get(entity);
        const Mat4 world = parent_world * data.local.matrix();
        visitor(entity, world);
        for (const Entity child : std::views::reverse(data.children)) {
            pending.emplace_back(child, world);
        }
    }
}

} // namespace nf::scene
