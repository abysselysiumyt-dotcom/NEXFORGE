// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/handle_pool.hpp"
#include "nexforge/core/math.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace nf::ray {

struct TextureTag;
using TextureHandle = Handle<TextureTag>;

/// What one operation does to a particle. In the order of the numbers in particle_motion.glsl.
enum class ParticleOp : std::uint8_t {
    // Once, when it appears.
    Initialize,       ///< Lifetime, size, colour, opacity.
    BoxLocation,      ///< Size.
    SphereLocation,   ///< Radius. Choice 1: only on the surface.
    RingLocation,     ///< Radius, thickness.
    CylinderLocation, ///< Radius, height. Choice 1: only on the surface.
    AddVelocity,      ///< Velocity.
    ConeVelocity,     ///< Speed, half of the angle in degrees.
    PointVelocity,    ///< Speed, point.
    InitialRotation,  ///< In degrees.
    // All the time, from one step to the next.
    Gravity,         ///< Strength, down in the world.
    Acceleration,    ///< Force.
    Drag,            ///< Strength.
    CurlNoise,       ///< Strength, size of the swirls, how fast they change.
    Vortex,          ///< Strength, pull to the axis.
    PointAttraction, ///< Strength, radius, point.
    Wind,            ///< Velocity, strength.
    SpeedLimit,      ///< Speed.
    Collision,       ///< Height in the world, bounce, friction. Choices: bounce, stick, vanish.
    KillVolume,      ///< Size of a box. Choices: kills outside or inside.
    // Only for how it is now. These can also follow from its age.
    Wobble,          ///< Strength.
    Orbit,           ///< Degrees per second.
    SizeOverLife,    ///< Factor.
    ColourOverLife,  ///< Factor.
    OpacityOverLife, ///< Factor.
    Spin,            ///< Degrees per second.
    ColourBySpeed,   ///< Factors for slow and fast, and the two speeds.
    SizeBySpeed,     ///< The same.
    Flicker,         ///< Amount, speed.
    SetValue,        ///< Value. Choices: position, move by, velocity, size, colour, opacity, angle.
};
inline constexpr std::size_t particle_op_count = 29;
/// Those from here on work from step to step, and those from the second on only for the moment.
inline constexpr ParticleOp first_step_op = ParticleOp::Gravity;
inline constexpr ParticleOp first_moment_op = ParticleOp::Wobble;

/// Where a number, a direction or a colour comes from.
struct ParticleInput {
    enum class Mode : std::uint8_t {
        Constant, ///< `a`
        Random,   ///< Between `a` and `b`
        Curve,    ///< Evenly spaced samples over the life of the particle.
        Formula,  ///< Steps of a calculation, see particle_motion.glsl.
    } mode = Mode::Constant;
    Vec3 a = {};
    Vec3 b = {};
    /// With Mode::Random: one random number for all three, for colours and single numbers.
    bool together = true;
    std::vector<Vec3> curve = {};
    std::vector<Vec2> formula = {}; ///< The kind of step, and its number.
};

struct ParticleOperation {
    ParticleOp op = ParticleOp::Initialize;
    std::uint32_t choice = 0;
    std::array<ParticleInput, 4> inputs = {};
};

/// What single particles look like.
enum class ParticleLook {
    Glow,    ///< A soft light.
    Smoke,   ///< A cloud, in the light of the scene.
    Flame,   ///< Tongues of fire.
    Spark,   ///< Bright and small.
    Drop,    ///< Water or snow, in the light of the scene.
    Picture, ///< One of your own. A glow if there is none.
};

struct ParticleBurst {
    std::uint32_t count = 0;
    float time = 0.0F; ///< In seconds after the emitter began, and again after each `duration`.
};

/// Shows each particle as a small picture that faces the camera.
struct ParticleSprite {
    ParticleLook look = ParticleLook::Glow;
    float glow = 0.0F;     ///< How much light of their colour they give off.
    float additive = 0.0F; ///< 0 covers what is behind, 1 only adds light, like fire.
    float stretch = 0.0F;  ///< Makes them as long as their way in so many seconds.
    /// For ParticleLook::Picture. It is multiplied with the colours.
    TextureHandle picture = {};
    /// A picture can hold several, in rows from the top left. Particles show them one after the
    /// other during their life.
    std::uint32_t columns = 1;
    std::uint32_t rows = 1;
};
/// Shows the way that a particle took.
struct ParticleTrail {
    float length = 0.4F; ///< In seconds.
    float width = 1.0F;  ///< Times the size of the particle.
    float glow = 1.0F;
    float additive = 1.0F;
};
/// Begins at the particles of another emitter.
struct ParticleSource {
    std::uint32_t emitter = 0; ///< Its place in the same list. It must not have a source itself.
    bool along = false;        ///< Along its way, and not when it dies.
    /// For each particle there. With `along`, for each second of its life.
    float count = 1.0F;
    float speed = 0.0F; ///< How much of its speed they begin with.
};

/// Makes many small things that fly around. Everything follows from the time, so the same time
/// always gives the same picture.
struct ParticleEmitter {
    Mat4 transform;         ///< Its size changes everything in proportion.
    double time = 0.0;      ///< In seconds, since it was switched on.
    std::uint32_t seed = 0; ///< Another number gives other particles.

    float rate = 0.0F; ///< New ones per second.
    std::vector<ParticleBurst> bursts;
    float duration = 1.0F; ///< When it ends, or repeats. In seconds, like all times.
    float delay = 0.0F;
    bool repeat = true;
    /// Instead of rate and bursts.
    std::optional<ParticleSource> source = {};

    /// In the order of the three parts of ParticleOp. Initialize has to be there, or they
    /// live for one second.
    std::vector<ParticleOperation> operations;
    std::optional<ParticleSprite> sprite = {};
    std::optional<ParticleTrail> trail = {};
};

/// The longest that a particle can live.
[[nodiscard]] float longest_life(const ParticleEmitter& emitter);

} // namespace nf::ray
