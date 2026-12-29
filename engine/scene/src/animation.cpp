// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/animation.hpp"

#include <algorithm>
#include <cmath>

namespace nf::scene {
namespace {

Vec3 mix(Vec3 a, Vec3 b, float t) { return a * (1.0F - t) + b * t; }

/// At an even speed, the short way round.
Quat mix(Quat a, Quat b, float t) {
    float cosine = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (cosine < 0.0F) {
        b = {-b.x, -b.y, -b.z, -b.w}; // The same rotation.
        cosine = -cosine;
    }
    float from = 1.0F - t;
    float to = t;
    if (cosine < 0.9995F) {
        const float angle = std::acos(cosine);
        from = std::sin(from * angle) / std::sin(angle);
        to = std::sin(to * angle) / std::sin(angle);
    }
    return normalise(Quat{a.x * from + b.x * to, a.y * from + b.y * to, a.z * from + b.z * to,
                          a.w * from + b.w * to});
}

float ease(Easing easing, float t) {
    switch (easing) {
    case Easing::Smooth:
        return t * t * (3.0F - 2.0F * t);
    case Easing::Linear:
        return t;
    case Easing::Hold:
        return 0.0F;
    }
    return t;
}

template <typename T>
T sample_keys(const std::vector<Key<T>>& keys, T rest, float time) {
    if (keys.empty()) {
        return rest;
    }
    const auto next = std::ranges::upper_bound(keys, time, {}, &Key<T>::time);
    if (next == keys.begin()) {
        return keys.front().value;
    }
    const Key<T>& before = *(next - 1);
    if (next == keys.end()) {
        return before.value;
    }
    const float t = (time - before.time) / (next->time - before.time);
    return mix(before.value, next->value, ease(before.easing, t));
}

template <typename T>
auto find_key(std::vector<Key<T>>& keys, float time) {
    return std::ranges::find_if(
        keys, [time](const Key<T>& key) { return std::abs(key.time - time) < same_time; });
}

template <typename T>
void set(std::vector<Key<T>>& keys, float time, const T& value, std::optional<Easing> easing) {
    const auto found = find_key(keys, time);
    if (found != keys.end()) {
        found->value = value;
        found->easing = easing.value_or(found->easing);
        return;
    }
    const auto place = std::ranges::upper_bound(keys, time, {}, &Key<T>::time);
    keys.insert(place, {time, value, easing.value_or(Easing::Smooth)});
}

/// Calls the function with the keys of a channel.
template <typename Animation, typename Function>
auto with_keys(Animation& animation, Channel channel, Function function) {
    switch (channel) {
    case Channel::Position:
        return function(animation.position);
    case Channel::Rotation:
        return function(animation.rotation);
    case Channel::Scale:
        break;
    }
    return function(animation.scale);
}

template <typename T>
bool in_order(const std::vector<Key<T>>& keys) {
    float last = -1.0F;
    for (const Key<T>& key : keys) {
        if (!(key.time >= 0.0F && key.time <= max_time && key.time > last)) {
            return false;
        }
        last = key.time;
    }
    return true;
}

} // namespace

std::vector<float> AnimationComponent::times(Channel channel) const {
    return with_keys(*this, channel, [](const auto& keys) {
        std::vector<float> times;
        for (const auto& key : keys) {
            times.push_back(key.time);
        }
        return times;
    });
}

Transform AnimationComponent::sample(const Transform& rest, float time) const {
    return {sample_keys(position, rest.position, time), sample_keys(rotation, rest.rotation, time),
            sample_keys(scale, rest.scale, time)};
}

void AnimationComponent::set_key(Channel channel, float time, const Transform& value,
                                 std::optional<Easing> easing) {
    switch (channel) {
    case Channel::Position:
        set(position, time, value.position, easing);
        break;
    case Channel::Rotation:
        set(rotation, time, value.rotation, easing);
        break;
    case Channel::Scale:
        set(scale, time, value.scale, easing);
        break;
    }
}

void AnimationComponent::remove_key(Channel channel, float time) {
    with_keys(*this, channel, [time](auto& keys) {
        if (const auto found = find_key(keys, time); found != keys.end()) {
            keys.erase(found);
        }
    });
}

std::optional<Easing> AnimationComponent::easing(Channel channel, float time) const {
    return with_keys(*this, channel, [time](const auto& keys) -> std::optional<Easing> {
        for (const auto& key : keys) {
            if (std::abs(key.time - time) < same_time) {
                return key.easing;
            }
        }
        return std::nullopt;
    });
}

Status AnimationComponent::check() const {
    if (!in_order(position) || !in_order(rotation) || !in_order(scale)) {
        return make_error(ErrorCode::InvalidArgument,
                          "The keys of an animation have to be in the order of their times, from 0 "
                          "to {} seconds",
                          max_time);
    }
    const auto finite = [](const Key<Vec3>& key) { return is_finite(key.value); };
    const auto turn = [](const Key<Quat>& key) { return Transform{{}, key.value}.valid(); };
    if (!std::ranges::all_of(position, finite) || !std::ranges::all_of(scale, finite) ||
        !std::ranges::all_of(rotation, turn)) {
        return make_error(ErrorCode::InvalidArgument,
                          "An animation has numbers that are not finite, or a rotation whose "
                          "length is not 1");
    }
    return {};
}

float Timeline::at(double seconds) const {
    const double end = length;
    if (!loop) {
        return static_cast<float>(std::min(seconds, end));
    }
    return static_cast<float>(seconds - end * std::floor(seconds / end));
}

} // namespace nf::scene
