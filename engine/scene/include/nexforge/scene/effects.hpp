// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <array>
#include <span>

namespace nf::scene {

/// A number of a ParticlesComponent, with its name in scene files and its limits.
struct ParticleNumber {
    const char* name;
    float ParticlesComponent::*value;
    float low;
    float high;
};
[[nodiscard]] std::span<const ParticleNumber> particle_numbers();
/// The same for its colours.
struct ParticleColour {
    const char* name;
    Vec3 ParticlesComponent::*value;
};
[[nodiscard]] std::span<const ParticleColour> particle_colours();

/// Ready-made effects of the Nex Particle System. Each is a group of entities, so that all
/// parts can be changed afterwards.
enum class Effect {
    Fire,
    Explosion,
    Smoke,
    Sparks,
    Fountain,
    Rain,
    Snow,
    Magic,
    Fireflies,
};
inline constexpr std::array all_effects{Effect::Fire,   Effect::Explosion, Effect::Smoke,
                                        Effect::Sparks, Effect::Fountain,  Effect::Rain,
                                        Effect::Snow,   Effect::Magic,     Effect::Fireflies};
[[nodiscard]] const char* name_of(Effect effect);

/// Adds one at the top level.
Entity add_effect(Scene& scene, Effect effect, Vec3 place);

} // namespace nf::scene
