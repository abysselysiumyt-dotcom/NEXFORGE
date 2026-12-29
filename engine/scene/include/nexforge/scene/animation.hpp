// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/scene/transform.hpp"

#include <array>
#include <optional>
#include <vector>

namespace nf::scene {

/// How a value changes from one key to the next.
enum class Easing {
    Smooth, ///< Starts and stops gently.
    Linear, ///< At the same speed all the way.
    Hold,   ///< Stays, and jumps at the next key.
};

/// What can be animated.
enum class Channel { Position, Rotation, Scale };
inline constexpr std::array all_channels{Channel::Position, Channel::Rotation, Channel::Scale};

template <typename T>
struct Key {
    float time = 0.0F; ///< In seconds.
    T value;
    Easing easing = Easing::Smooth; ///< On the way to the next key.

    friend bool operator==(const Key&, const Key&) = default;
};

/// Moves an entity over time, relative to its parent. A channel without keys is not
/// animated. Keys are in the order of their times, which all differ within a channel.
struct AnimationComponent {
    std::vector<Key<Vec3>> position;
    /// Turns the short way round from one key to the next, so a full turn needs keys in
    /// between.
    std::vector<Key<Quat>> rotation;
    std::vector<Key<Vec3>> scale;

    [[nodiscard]] bool empty() const {
        return position.empty() && rotation.empty() && scale.empty();
    }
    [[nodiscard]] bool animates(Channel channel) const { return !times(channel).empty(); }
    [[nodiscard]] std::vector<float> times(Channel channel) const;

    /// The transform at a time. Channels without keys come from `rest`. Before the first
    /// key and after the last one, nothing changes.
    [[nodiscard]] Transform sample(const Transform& rest, float time) const;

    /// Sets the key at a time to the value in the transform. An existing key keeps its
    /// easing, unless one is given. Times closer than `same_time` are the same.
    void set_key(Channel channel, float time, const Transform& value,
                 std::optional<Easing> easing = std::nullopt);
    /// Nothing happens if there is no such key.
    void remove_key(Channel channel, float time);
    /// Nothing if there is no such key.
    [[nodiscard]] std::optional<Easing> easing(Channel channel, float time) const;

    /// Fails if the keys are not in order, or have numbers that are not valid.
    [[nodiscard]] Status check() const;

    friend bool operator==(const AnimationComponent&, const AnimationComponent&) = default;
};

/// Keys nearer to each other than this are the same key.
inline constexpr float same_time = 0.0005F;
/// The longest animation, in seconds.
inline constexpr float max_time = 3600.0F;

/// How long the animation of a scene is, and what happens then.
struct Timeline {
    float length = 5.0F; ///< In seconds.
    bool loop = true;    ///< Begins again, instead of staying at the end.

    /// The place on the timeline after playing for so long.
    [[nodiscard]] float at(double seconds) const;

    friend bool operator==(const Timeline&, const Timeline&) = default;
};

} // namespace nf::scene
