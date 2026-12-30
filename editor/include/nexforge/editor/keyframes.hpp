// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/editor/document.hpp"

#include <compare>
#include <span>
#include <vector>

namespace nf::editor {

/// Names one key in a document.
struct KeyRef {
    scene::EntityId entity;
    scene::Channel channel = scene::Channel::Position;
    float time = 0.0F;

    friend auto operator<=>(const KeyRef&, const KeyRef&) = default;
};

/// Animations with changed keys, and where the keys are now.
struct KeyEdit {
    std::vector<AnimationChange> changes;
    std::vector<KeyRef> keys;
};

/// Moves keys in time, all by the same amount, which is limited so that none ends up before
/// 0. A key that lands on another one replaces it. `scene` is how things were before the
/// drag, so that nothing is lost when passing over other keys.
[[nodiscard]] KeyEdit move_keys(const scene::Scene& scene, std::span<const KeyRef> keys,
                                float seconds);
[[nodiscard]] KeyEdit remove_keys(const scene::Scene& scene, std::span<const KeyRef> keys);
[[nodiscard]] KeyEdit ease_keys(const scene::Scene& scene, std::span<const KeyRef> keys,
                                scene::Easing easing);

/// Ready-made animations for beginners, over the whole timeline and fit for repeating.
/// Day turns a sky once around, from where it is.
enum class Preset { Spin, Float, Pulse, Day };
[[nodiscard]] scene::AnimationComponent make_preset(Preset preset, const scene::Transform& rest,
                                                    float length);

/// The nearest key of any of these entities before or after a time.
[[nodiscard]] std::optional<float> neighbour_key(const scene::Scene& scene,
                                                 std::span<const scene::EntityId> entities,
                                                 float time, bool after);

} // namespace nf::editor
