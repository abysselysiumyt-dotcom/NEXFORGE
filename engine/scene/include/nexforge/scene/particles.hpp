// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/math.hpp"
#include "nexforge/core/result.hpp"
#include "nexforge/core/unique_id.hpp"
#include "nexforge/scene/formula.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The Nex Particle System. An emitter is a stack of modules, each of which does one thing.
namespace nf::scene {

/// When a module does its work. An emitter goes through them in this order.
enum class ModuleGroup : std::uint8_t {
    Emitter, ///< How many particles there are, and when.
    Spawn,   ///< Once for each particle, when it appears.
    Update,  ///< While it lives.
    Render,  ///< What it looks like.
};
inline constexpr std::size_t module_group_count = 4;
[[nodiscard]] const char* name_of(ModuleGroup group);

enum class ModuleType : std::uint8_t {
    // Emitter
    EmitterState,
    SpawnRate,
    SpawnBurst,
    SpawnFromOther,
    // Spawn. From here to ParticleState, in the order of ray::ParticleOp.
    Initialize,
    BoxLocation,
    SphereLocation,
    RingLocation,
    CylinderLocation,
    AddVelocity,
    ConeVelocity,
    PointVelocity,
    InitialRotation,
    // Update
    Gravity,
    Acceleration,
    Drag,
    CurlNoise,
    Vortex,
    PointAttraction,
    Wind,
    SpeedLimit,
    Collision,
    KillVolume,
    Wobble,
    Orbit,
    SizeOverLife,
    ColourOverLife,
    OpacityOverLife,
    Spin,
    ColourBySpeed,
    SizeBySpeed,
    Flicker,
    SetValue,
    // Render
    Sprite,
    Trail,
};
inline constexpr std::size_t module_type_count = 35;

struct CurveKey {
    float time = 0.0F; ///< From 0, when the particle appears, to 1, when it vanishes.
    Vec3 value;

    friend bool operator==(const CurveKey&, const CurveKey&) = default;
};
inline constexpr std::size_t max_curve_keys = 32;

/// Where an input of a module has its value from. Single numbers use only x.
struct ModuleValue {
    enum class Mode : std::uint8_t {
        Constant,
        Random,  ///< Between `value` and `other`, different for each particle.
        Curve,   ///< Follows the life of the particle.
        Formula, ///< Calculated, see compile_formula().
    } mode = Mode::Constant;
    Vec3 value;
    Vec3 other;
    std::vector<CurveKey> curve; ///< In the order of their times.
    bool smooth = false;         ///< The curve is flat at each key, or else it has corners.
    std::string formula;

    [[nodiscard]] static ModuleValue constant(Vec3 value);
    [[nodiscard]] static ModuleValue constant(float value) {
        return constant(Vec3{value, value, value});
    }
    [[nodiscard]] static ModuleValue random(Vec3 low, Vec3 high);
    [[nodiscard]] static ModuleValue random(float low, float high);
    [[nodiscard]] static ModuleValue from(std::vector<CurveKey> keys, bool smooth = false);
    /// With a formula.
    [[nodiscard]] static ModuleValue calculated(std::string formula);

    /// The curve at a moment of the life.
    [[nodiscard]] Vec3 at(float life) const;

    friend bool operator==(const ModuleValue&, const ModuleValue&) = default;
};

struct ParticleModule {
    ModuleType type = ModuleType::Initialize;
    bool enabled = true;
    std::uint8_t choice = 0;             ///< Which of ModuleInfo::choices.
    std::vector<ModuleValue> inputs;     ///< One for each of ModuleInfo::inputs.
    std::optional<AssetId> picture = {}; ///< Only for Sprite.
    std::string source; ///< Only for SpawnFromOther: the name of an emitter beside it.

    friend bool operator==(const ParticleModule&, const ParticleModule&) = default;
};

/// What an input of a kind of module is.
struct InputInfo {
    enum class Kind : std::uint8_t { Number, Direction, Colour } kind = Kind::Number;
    const char* key = "";   ///< In files.
    const char* label = ""; ///< On the screen.
    Vec3 usual;
    float low = 0.0F;
    float high = 1.0F;
    const char* format = "%.2f";
    bool fixed = false; ///< The same for all particles, so only Mode::Constant works.
    const char* help = "";

    [[nodiscard]] std::size_t components() const { return kind == Kind::Number ? 1 : 3; }
};
struct ModuleInfo {
    ModuleType type;
    ModuleGroup group;
    const char* key;
    const char* label;
    const char* help;
    bool once = false; ///< An emitter can have only one.
    std::span<const InputInfo> inputs;
    std::span<const char* const> choices; ///< The names of a selection, in files in lower case.
};
/// All of them, in the order of ModuleType.
[[nodiscard]] std::span<const ModuleInfo> module_catalogue();
[[nodiscard]] const ModuleInfo& info_of(ModuleType type);
/// With its usual values.
[[nodiscard]] ParticleModule make_module(ModuleType type);

/// The choice of the module Sprite that shows a picture of the project.
inline constexpr std::uint8_t picture_look = 5;
inline constexpr std::size_t max_modules = 48;

/// Makes particles: fire, smoke, sparks, rain and the like. They begin where the entity is, and its
/// scale changes everything in proportion.
struct ParticlesComponent {
    /// As if made of SimpleParticles{}, in effects.hpp.
    ParticlesComponent();
    explicit ParticlesComponent(std::vector<ParticleModule> stack) : modules(std::move(stack)) {}

    bool enabled = true;                 ///< Off hides it without losing its settings.
    std::vector<ParticleModule> modules; ///< Those of earlier groups come first.

    /// The first enabled one of this type. Null if there is none.
    [[nodiscard]] const ParticleModule* find(ModuleType type) const;
    [[nodiscard]] ParticleModule* find(ModuleType type);
    /// At the end of its group.
    ParticleModule& add(ParticleModule module);

    /// The first value of an input of a module, or what `otherwise` says if it is not there.
    [[nodiscard]] float number(ModuleType type, std::size_t input, float otherwise = 0.0F) const;

    [[nodiscard]] Status check() const;

    friend bool operator==(const ParticlesComponent&, const ParticlesComponent&) = default;
};

} // namespace nf::scene
