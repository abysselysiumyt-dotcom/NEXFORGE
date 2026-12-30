// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/keyframes.hpp"

#include "nexforge/scene/sky.hpp"

#include <algorithm>
#include <functional>
#include <map>

namespace nf::editor {
namespace {

using scene::AnimationComponent;
using scene::Channel;
using scene::Entity;
using scene::EntityId;

/// Calls the function for each animation that has some of the keys.
KeyEdit edit(const scene::Scene& scene, std::span<const KeyRef> keys,
             const std::function<void(AnimationComponent&, std::span<const KeyRef>, KeyEdit&)>& f) {
    std::map<EntityId, std::vector<KeyRef>> by_entity;
    for (const KeyRef& key : keys) {
        by_entity[key.entity].push_back(key);
    }
    KeyEdit result;
    for (const auto& [id, own] : by_entity) {
        const Entity entity = scene.find(id);
        if (entity == Entity{} || !scene.components(entity).animation) {
            continue;
        }
        AnimationComponent animation = *scene.components(entity).animation;
        f(animation, own, result);
        result.changes.push_back(
            {id, animation.empty() ? std::nullopt : std::optional(std::move(animation))});
    }
    return result;
}

} // namespace

KeyEdit move_keys(const scene::Scene& scene, std::span<const KeyRef> keys, float seconds) {
    for (const KeyRef& key : keys) {
        seconds = std::clamp(seconds, -key.time, scene::max_time - key.time);
    }
    return edit(scene, keys, [&](AnimationComponent& animation, auto own, KeyEdit& result) {
        const AnimationComponent before = animation;
        for (const KeyRef& key : own) {
            animation.remove_key(key.channel, key.time);
        }
        for (const KeyRef& key : own) {
            const float time = std::max(key.time + seconds, 0.0F);
            animation.set_key(key.channel, time, before.sample({}, key.time),
                              before.easing(key.channel, key.time));
            result.keys.push_back({key.entity, key.channel, time});
        }
    });
}

KeyEdit remove_keys(const scene::Scene& scene, std::span<const KeyRef> keys) {
    return edit(scene, keys, [](AnimationComponent& animation, auto own, KeyEdit&) {
        for (const KeyRef& key : own) {
            animation.remove_key(key.channel, key.time);
        }
    });
}

KeyEdit ease_keys(const scene::Scene& scene, std::span<const KeyRef> keys, scene::Easing easing) {
    return edit(scene, keys, [&](AnimationComponent& animation, auto own, KeyEdit& result) {
        for (const KeyRef& key : own) {
            animation.set_key(key.channel, key.time, animation.sample({}, key.time), easing);
            result.keys.push_back(key);
        }
    });
}

AnimationComponent make_preset(Preset preset, const scene::Transform& rest, float length) {
    AnimationComponent animation;
    const auto at = [&](float part) { return length * part; };
    scene::Transform changed = rest;
    switch (preset) {
    case Preset::Spin:
        // Four steps, because each one turns the short way round.
        for (int step = 0; step <= 4; ++step) {
            const float part = static_cast<float>(step) / 4.0F;
            changed.rotation =
                normalise(axis_angle({0.0F, 1.0F, 0.0F}, radians(360.0F) * part) * rest.rotation);
            animation.set_key(Channel::Rotation, at(part), changed, scene::Easing::Linear);
        }
        break;
    case Preset::Day:
        for (int step = 0; step <= 4; ++step) {
            const float part = static_cast<float>(step) / 4.0F;
            changed.rotation = normalise(scene::sky_rotation(12.0F + 24.0F * part) * rest.rotation);
            animation.set_key(Channel::Rotation, at(part), changed, scene::Easing::Linear);
        }
        break;
    case Preset::Float:
        changed.position.y += 1.0F;
        animation.set_key(Channel::Position, 0.0F, rest);
        animation.set_key(Channel::Position, at(0.5F), changed);
        animation.set_key(Channel::Position, at(1.0F), rest);
        break;
    case Preset::Pulse:
        changed.scale = rest.scale * 1.25F;
        animation.set_key(Channel::Scale, 0.0F, rest);
        animation.set_key(Channel::Scale, at(0.5F), changed);
        animation.set_key(Channel::Scale, at(1.0F), rest);
        break;
    }
    return animation;
}

std::optional<float> neighbour_key(const scene::Scene& scene, std::span<const EntityId> entities,
                                   float time, bool after) {
    std::optional<float> best;
    for (const EntityId id : entities) {
        const Entity entity = scene.find(id);
        if (entity == Entity{} || !scene.components(entity).animation) {
            continue;
        }
        for (const Channel channel : scene::all_channels) {
            for (const float t : scene.components(entity).animation->times(channel)) {
                const bool beyond =
                    after ? t > time + scene::same_time : t < time - scene::same_time;
                if (beyond && (!best || (after ? t < *best : t > *best))) {
                    best = t;
                }
            }
        }
    }
    return best;
}

} // namespace nf::editor
