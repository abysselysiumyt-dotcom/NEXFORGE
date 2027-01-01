// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace nf::scene {

/// A particle emitter with a fixed list of settings. Files had these up to format 12, and the
/// ready-made effects are still written like this. +Y is where they fly to.
struct SimpleParticles {
    enum class Look { Glow, Smoke, Flame, Spark, Drop, Picture } look = Look::Glow;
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

    friend bool operator==(const SimpleParticles&, const SimpleParticles&) = default;
};

/// The same as a stack of modules.
[[nodiscard]] std::vector<ParticleModule> modules_from(const SimpleParticles& from);

/// A number of SimpleParticles, with its name in scene files and its limits.
struct ParticleNumber {
    const char* name;
    float SimpleParticles::*value;
    float low;
    float high;
};
[[nodiscard]] std::span<const ParticleNumber> particle_numbers();
/// The same for its colours.
struct ParticleColour {
    const char* name;
    Vec3 SimpleParticles::*value;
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
    Fireworks,
    Tornado,
    Portal,
};
inline constexpr std::array all_effects{Effect::Fire,      Effect::Explosion, Effect::Smoke,
                                        Effect::Sparks,    Effect::Fountain,  Effect::Rain,
                                        Effect::Snow,      Effect::Magic,     Effect::Fireflies,
                                        Effect::Fireworks, Effect::Tornado,   Effect::Portal};
[[nodiscard]] const char* name_of(Effect effect);

/// Adds one at the top level.
Entity add_effect(Scene& scene, Effect effect, Vec3 place);

/// One of the parts that make particles.
struct EffectEmitter {
    const char* name;
    ParticlesComponent particles;
    Transform place; ///< Within the effect.
};
[[nodiscard]] std::vector<EffectEmitter> emitters_of(Effect effect);

/// Adds a group with a single plain emitter, to begin an effect of one's own.
Entity add_empty_effect(Scene& scene);

/// The emitters that belong to an effect: itself, and what is right below it.
[[nodiscard]] std::vector<Entity> emitters_in(const Scene& scene, Entity effect);
/// The effect that an entity is part of, or nothing.
[[nodiscard]] Entity effect_around(const Scene& scene, Entity entity);

/// Effects are saved as scenes with one entity at the top level, everything else below it.
inline constexpr std::string_view effect_file_extension = ".nfeffect";
[[nodiscard]] Status check_effect(const Scene& scene);

} // namespace nf::scene
