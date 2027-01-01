// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/particles.hpp"

#include "nexforge/scene/effects.hpp"

#include <algorithm>
#include <cmath>

namespace nf::scene {
namespace {

using Kind = InputInfo::Kind;
using Group = ModuleGroup;
using T = ModuleType;

constexpr InputInfo number(const char* key, const char* label, float usual, float low, float high,
                           const char* format, const char* help) {
    return {Kind::Number, key, label, {usual, usual, usual}, low, high, format, false, help};
}
/// One that is the same for all particles.
constexpr InputInfo setting(const char* key, const char* label, float usual, float low, float high,
                            const char* format, const char* help) {
    return {Kind::Number, key, label, {usual, usual, usual}, low, high, format, true, help};
}
constexpr InputInfo direction(const char* key, const char* label, Vec3 usual, float low, float high,
                              const char* format, const char* help) {
    return {Kind::Direction, key, label, usual, low, high, format, false, help};
}
constexpr InputInfo colour(const char* key, const char* label, Vec3 usual, const char* help) {
    return {Kind::Colour, key, label, usual, 0.0F, 1000.0F, "%.2f", false, help};
}

constexpr float far = 1000.0F;

constexpr std::array state_inputs{
    setting("duration", "Duration", 2.0F, 0.05F, 3600.0F, "%.2f s",
            "Until it ends, or begins again. Bursts come once in this time"),
    setting("delay", "Delay", 0.0F, 0.0F, 3600.0F, "%.2f s", "Before anything happens"),
};
constexpr std::array rate_inputs{
    setting("rate", "Per second", 40.0F, 0.0F, 20000.0F, "%.0f", "New particles in each second")};
constexpr std::array burst_inputs{
    setting("count", "How many", 30.0F, 0.0F, 20000.0F, "%.0f", "That appear together"),
    setting("time", "When", 0.0F, 0.0F, 3600.0F, "%.2f s", "After the emitter began"),
};
constexpr std::array other_inputs{
    setting("count", "How many", 20.0F, 0.0F, 2000.0F, "%.0f",
            "For each particle of the other emitter. Along its way: per second"),
    setting("speed", "Keep speed", 0.2F, 0.0F, 1.0F, "%.2f",
            "How much of the speed of the other particle they begin with"),
};
constexpr std::array initialize_inputs{
    number("lifetime", "Lifetime", 1.5F, 0.02F, 120.0F, "%.2f s", "How long each one lives"),
    number("size", "Size", 0.15F, 0.0F, far, "%.3f m", "How large it is in the beginning"),
    colour("colour", "Colour", {1.0F, 1.0F, 1.0F}, "In the beginning"),
    number("opacity", "Opacity", 1.0F, 0.0F, 1.0F, "%.2f", "How much it covers what is behind"),
};
constexpr std::array box_inputs{direction("size", "Size", {1.0F, 1.0F, 1.0F}, 0.0F, 10000.0F,
                                          "%.2f", "They begin somewhere in this box")};
constexpr std::array sphere_inputs{
    number("radius", "Radius", 0.5F, 0.0F, 10000.0F, "%.2f m", "They begin in this ball")};
constexpr std::array ring_inputs{
    number("radius", "Radius", 1.0F, 0.0F, 10000.0F, "%.2f m", "Of the ring, which lies flat"),
    number("thickness", "Thickness", 0.1F, 0.0F, 10000.0F, "%.2f m", "Of the ring"),
};
constexpr std::array cylinder_inputs{
    number("radius", "Radius", 0.5F, 0.0F, 10000.0F, "%.2f m", "Of the cylinder"),
    number("height", "Height", 1.0F, 0.0F, 10000.0F, "%.2f m", "Of the cylinder"),
};
constexpr std::array velocity_inputs{
    direction("velocity", "Speed", {0.0F, 1.0F, 0.0F}, -far, far, "%.2f", "In metres per second")};
constexpr std::array cone_inputs{
    number("speed", "Speed", 1.0F, -far, far, "%.2f m/s", "Along the green axis of the emitter"),
    number("angle", "Cone", 20.0F, 0.0F, 180.0F, "%.0f\xC2\xB0",
           "0 is a beam, 180 is to all sides"),
};
constexpr std::array point_inputs{
    number("speed", "Speed", 2.0F, -far, far, "%.2f m/s", "Away from the point. Below 0, to it"),
    direction("point", "Point", {}, -10000.0F, 10000.0F, "%.2f", "Seen from the emitter"),
};
constexpr std::array rotation_inputs{
    number("angle", "Angle", 0.0F, -36000.0F, 36000.0F, "%.0f\xC2\xB0", "How far it is turned")};
constexpr std::array gravity_inputs{number("strength", "Strength", 9.8F, -far, far,
                                           "%.2f m/s\xC2\xB2",
                                           "9.8 falls like a stone. Below 0, it rises")};
constexpr std::array acceleration_inputs{direction("acceleration", "Force", {0.0F, 1.0F, 0.0F},
                                                   -far, far, "%.2f",
                                                   "In metres per second, in each second")};
constexpr std::array drag_inputs{
    number("drag", "Drag", 1.0F, 0.0F, 100.0F, "%.2f", "How strongly the air slows them down")};
constexpr std::array curl_inputs{
    number("strength", "Strength", 3.0F, 0.0F, far, "%.2f", "How strongly it pushes them around"),
    setting("size", "Swirl size", 1.0F, 0.01F, far, "%.2f m", "How large the swirls are"),
    setting("speed", "Change", 0.3F, 0.0F, 100.0F, "%.2f", "How fast the swirls change"),
};
constexpr std::array vortex_inputs{
    number("strength", "Strength", 6.0F, -far, far, "%.2f", "Pushes them around the green axis"),
    number("pull", "Pull", 3.0F, -far, far, "%.2f", "Towards the axis. Below 0, away from it"),
};
constexpr std::array attraction_inputs{
    number("strength", "Strength", 5.0F, -far, far, "%.2f", "Below 0, it pushes them away"),
    setting("radius", "Radius", 0.0F, 0.0F, 10000.0F, "%.2f m",
            "Nothing happens farther away. 0 is everywhere"),
    direction("point", "Point", {0.0F, 1.0F, 0.0F}, -10000.0F, 10000.0F, "%.2f",
              "Seen from the emitter"),
};
constexpr std::array wind_inputs{
    direction("velocity", "Wind", {2.0F, 0.0F, 0.0F}, -far, far, "%.2f", "In metres per second"),
    number("strength", "Strength", 1.0F, 0.0F, 100.0F, "%.2f", "How fast they follow it"),
};
constexpr std::array limit_inputs{
    number("speed", "At most", 5.0F, 0.0F, far, "%.2f m/s", "They never get faster")};
constexpr std::array collision_inputs{
    setting("height", "Ground", 0.0F, -10000.0F, 10000.0F, "%.2f m", "Its height in the world"),
    number("bounce", "Bounce", 0.5F, 0.0F, 1.0F, "%.2f", "0 stays down, 1 bounces back as fast"),
    number("friction", "Friction", 0.2F, 0.0F, 1.0F, "%.2f", "How much it slows them at each hit"),
};
constexpr std::array kill_inputs{
    direction("size", "Box", {4.0F, 4.0F, 4.0F}, 0.0F, 10000.0F, "%.2f", "Around the emitter")};
constexpr std::array wobble_inputs{
    number("strength", "Strength", 0.3F, 0.0F, far, "%.2f m/s", "Each one sways in its own way")};
constexpr std::array orbit_inputs{number("speed", "Speed", 90.0F, -3600.0F, 3600.0F,
                                         "%.0f\xC2\xB0/s",
                                         "Everything turns around the green axis")};
constexpr std::array size_life_inputs{
    number("scale", "Scale", 1.0F, 0.0F, far, "%.2f", "Times the size in the beginning")};
constexpr std::array colour_life_inputs{
    colour("colour", "Colour", {1.0F, 1.0F, 1.0F}, "Times the colour in the beginning")};
constexpr std::array opacity_life_inputs{
    number("scale", "Scale", 1.0F, 0.0F, 1.0F, "%.2f", "Times the opacity in the beginning")};
constexpr std::array spin_inputs{
    number("speed", "Speed", 90.0F, -3600.0F, 3600.0F, "%.0f\xC2\xB0/s", "How fast it turns")};
constexpr std::array colour_speed_inputs{
    colour("slow", "Slow", {0.2F, 0.3F, 1.0F}, "Times the colour when it is slow"),
    colour("fast", "Fast", {1.0F, 0.5F, 0.2F}, "Times the colour when it is fast"),
    setting("low", "Slow is", 0.0F, 0.0F, far, "%.2f m/s", "And everything below"),
    setting("high", "Fast is", 5.0F, 0.0F, far, "%.2f m/s", "And everything above"),
};
constexpr std::array size_speed_inputs{
    number("slow", "Slow", 0.5F, 0.0F, far, "%.2f", "Times the size when it is slow"),
    number("fast", "Fast", 1.5F, 0.0F, far, "%.2f", "Times the size when it is fast"),
    setting("low", "Slow is", 0.0F, 0.0F, far, "%.2f m/s", "And everything below"),
    setting("high", "Fast is", 5.0F, 0.0F, far, "%.2f m/s", "And everything above"),
};
constexpr std::array flicker_inputs{
    number("amount", "Amount", 0.5F, 0.0F, 1.0F, "%.2f", "How dark it gets"),
    number("speed", "Speed", 8.0F, 0.0F, far, "%.1f", "How often in a second"),
};
constexpr std::array set_inputs{
    direction("value", "Value", {}, -10000.0F, 10000.0F, "%.3f",
              "A formula fits best here. Single numbers use only the first part")};
constexpr std::array sprite_inputs{
    setting("glow", "Glow", 1.0F, 0.0F, far, "%.2f", "How much light of its colour it gives off"),
    setting("additive", "Add light", 1.0F, 0.0F, 1.0F, "%.2f",
            "0 covers like smoke, 1 only adds light like fire"),
    setting("stretch", "Stretch", 0.0F, 0.0F, 10.0F, "%.3f s", "Makes fast ones long"),
    setting("columns", "Columns", 1.0F, 1.0F, 64.0F, "%.0f",
            "For a picture with several in it, shown one after the other"),
    setting("rows", "Rows", 1.0F, 1.0F, 64.0F, "%.0f", "The same from top to bottom"),
};
constexpr std::array trail_inputs{
    setting("length", "Length", 0.4F, 0.01F, 20.0F, "%.2f s", "How long ago it begins"),
    setting("width", "Width", 0.5F, 0.0F, 100.0F, "%.2f", "Times the size of the particle"),
    setting("glow", "Glow", 1.0F, 0.0F, far, "%.2f", "How much light of its colour it gives off"),
    setting("additive", "Add light", 1.0F, 0.0F, 1.0F, "%.2f",
            "0 covers like smoke, 1 only adds light like fire"),
};

constexpr std::array state_choices{"Forever", "Once"};
constexpr std::array other_choices{"When it dies", "Along its way"};
constexpr std::array filled_choices{"Inside", "Surface"};
constexpr std::array collision_choices{"Bounce", "Stick", "Vanish"};
constexpr std::array kill_choices{"Outside", "Inside"};
constexpr std::array set_choices{"Position", "Move by", "Velocity", "Size",
                                 "Colour",   "Opacity", "Angle"};
constexpr std::array sprite_choices{"Glow", "Smoke", "Flame", "Spark", "Drop", "Picture"};
constexpr std::span<const char* const> none;

constexpr std::array<ModuleInfo, module_type_count> catalogue{{
    {T::EmitterState, Group::Emitter, "emitter_state", "Emitter state",
     "How long it runs, and whether it begins again", true, state_inputs, state_choices},
    {T::SpawnRate, Group::Emitter, "spawn_rate", "Spawn rate", "New particles all the time", true,
     rate_inputs, none},
    {T::SpawnBurst, Group::Emitter, "spawn_burst", "Spawn burst",
     "Many at once, as in an explosion", false, burst_inputs, none},
    {T::SpawnFromOther, Group::Emitter, "spawn_from_other", "Spawn from other",
     "Where particles of another emitter die, or along their way. For fireworks", true,
     other_inputs, other_choices},
    {T::Initialize, Group::Spawn, "initialize", "Initialize particle",
     "Life, size, colour and opacity", true, initialize_inputs, none},
    {T::BoxLocation, Group::Spawn, "box_location", "Box location", "They begin in a box", false,
     box_inputs, none},
    {T::SphereLocation, Group::Spawn, "sphere_location", "Sphere location",
     "They begin in or on a ball", false, sphere_inputs, filled_choices},
    {T::RingLocation, Group::Spawn, "ring_location", "Ring location", "They begin in a ring", false,
     ring_inputs, none},
    {T::CylinderLocation, Group::Spawn, "cylinder_location", "Cylinder location",
     "They begin in or on a cylinder", false, cylinder_inputs, filled_choices},
    {T::AddVelocity, Group::Spawn, "add_velocity", "Add velocity", "They fly in a direction", false,
     velocity_inputs, none},
    {T::ConeVelocity, Group::Spawn, "cone_velocity", "Velocity in a cone",
     "They fly within a cone, or to all sides", false, cone_inputs, none},
    {T::PointVelocity, Group::Spawn, "point_velocity", "Velocity from a point",
     "They fly away from a point", false, point_inputs, none},
    {T::InitialRotation, Group::Spawn, "initial_rotation", "Initial rotation",
     "How they are turned when they appear", false, rotation_inputs, none},
    {T::Gravity, Group::Update, "gravity", "Gravity force", "Pulls them down", false,
     gravity_inputs, none},
    {T::Acceleration, Group::Update, "acceleration", "Acceleration force",
     "Pushes them in a direction", false, acceleration_inputs, none},
    {T::Drag, Group::Update, "drag", "Drag", "The air slows them down", false, drag_inputs, none},
    {T::CurlNoise, Group::Update, "curl_noise", "Curl noise force",
     "Swirls them around like smoke in the air", false, curl_inputs, none},
    {T::Vortex, Group::Update, "vortex", "Vortex force", "Like a whirlwind", false, vortex_inputs,
     none},
    {T::PointAttraction, Group::Update, "point_attraction", "Point attraction force",
     "Pulls them to a point", false, attraction_inputs, none},
    {T::Wind, Group::Update, "wind", "Wind force", "Takes them along", false, wind_inputs, none},
    {T::SpeedLimit, Group::Update, "speed_limit", "Speed limit", "They do not get too fast", false,
     limit_inputs, none},
    {T::Collision, Group::Update, "collision", "Collision with the ground",
     "They bounce, stick or vanish at a height", false, collision_inputs, collision_choices},
    {T::KillVolume, Group::Update, "kill_volume", "Kill particles in a box",
     "They vanish when they leave a box, or get into it", false, kill_inputs, kill_choices},
    {T::Wobble, Group::Update, "wobble", "Wobble", "Each one sways in its own way", false,
     wobble_inputs, none},
    {T::Orbit, Group::Update, "orbit", "Orbit", "Turns everything around the emitter", false,
     orbit_inputs, none},
    {T::SizeOverLife, Group::Update, "size_over_life", "Scale size", "Grows or shrinks", false,
     size_life_inputs, none},
    {T::ColourOverLife, Group::Update, "colour_over_life", "Scale colour", "Changes its colour",
     false, colour_life_inputs, none},
    {T::OpacityOverLife, Group::Update, "opacity_over_life", "Scale opacity",
     "Appears and vanishes softly", false, opacity_life_inputs, none},
    {T::Spin, Group::Update, "spin", "Sprite rotation rate", "Turns around its middle", false,
     spin_inputs, none},
    {T::ColourBySpeed, Group::Update, "colour_by_speed", "Scale colour by speed",
     "Another colour for fast ones", false, colour_speed_inputs, none},
    {T::SizeBySpeed, Group::Update, "size_by_speed", "Scale size by speed",
     "Another size for fast ones", false, size_speed_inputs, none},
    {T::Flicker, Group::Update, "flicker", "Flicker", "Gets darker and brighter", false,
     flicker_inputs, none},
    {T::SetValue, Group::Update, "set", "Set parameter",
     "Sets its place, speed, size or colour, for example with a formula", false, set_inputs,
     set_choices},
    {T::Sprite, Group::Render, "sprite", "Sprite renderer", "Shows each one as a small picture",
     true, sprite_inputs, sprite_choices},
    {T::Trail, Group::Render, "trail", "Trail renderer", "Each one draws a line behind itself",
     true, trail_inputs, none},
}};
constexpr bool in_order() {
    for (std::size_t i = 0; i < catalogue.size(); ++i) {
        if (static_cast<std::size_t>(catalogue[i].type) != i) {
            return false;
        }
    }
    return true;
}
static_assert(in_order());

Status check_value(const ModuleValue& value, const ModuleInfo& module, const InputInfo& input) {
    const auto wrong = [&](std::string_view what) {
        return make_error(ErrorCode::InvalidArgument, "{} of \"{}\" {}", input.label, module.label,
                          what);
    };
    const auto within = [&](Vec3 v) {
        const auto one = [&](float number) { return number >= input.low && number <= input.high; };
        return one(v.x) && (input.components() == 1 || (one(v.y) && one(v.z)));
    };
    if (input.fixed && value.mode != ModuleValue::Mode::Constant) {
        return wrong("has to be a single value");
    }
    const std::string range = std::format("has to be from {} to {}", input.low, input.high);
    switch (value.mode) {
    case ModuleValue::Mode::Constant:
        return within(value.value) ? Status() : wrong(range);
    case ModuleValue::Mode::Random:
        return within(value.value) && within(value.other) ? Status() : wrong(range);
    case ModuleValue::Mode::Curve: {
        if (value.curve.empty() || value.curve.size() > max_curve_keys) {
            return wrong("needs a curve with 1 to 32 points");
        }
        float last = 0.0F;
        for (const CurveKey& key : value.curve) {
            if (!(key.time >= last && key.time <= 1.0F)) {
                return wrong("has points that are not in order between 0 and 1");
            }
            if (!within(key.value)) {
                return wrong(range);
            }
            last = key.time;
        }
        return {};
    }
    case ModuleValue::Mode::Formula:
        if (value.formula.size() > 500) {
            return wrong("has a formula that is too long");
        }
        if (const auto steps = compile_formula(value.formula, input.components()); !steps) {
            return wrong("has a formula with a mistake. " + steps.error().message);
        }
        return {};
    }
    return {};
}

} // namespace

const char* name_of(ModuleGroup group) {
    static constexpr std::array names{"Emitter update", "Particle spawn", "Particle update",
                                      "Render"};
    return names.at(static_cast<std::size_t>(group));
}

ModuleValue ModuleValue::constant(Vec3 value) {
    ModuleValue result;
    result.value = value;
    result.other = value;
    return result;
}

ModuleValue ModuleValue::random(Vec3 low, Vec3 high) {
    ModuleValue result;
    result.mode = Mode::Random;
    result.value = low;
    result.other = high;
    return result;
}

ModuleValue ModuleValue::random(float low, float high) {
    return random(Vec3{low, low, low}, Vec3{high, high, high});
}

ModuleValue ModuleValue::calculated(std::string formula) {
    ModuleValue result;
    result.mode = Mode::Formula;
    result.formula = std::move(formula);
    return result;
}

ModuleValue ModuleValue::from(std::vector<CurveKey> keys, bool smooth) {
    ModuleValue result;
    result.mode = Mode::Curve;
    result.value = result.other = keys.front().value;
    result.curve = std::move(keys);
    result.smooth = smooth;
    return result;
}

Vec3 ModuleValue::at(float life) const {
    if (curve.empty()) {
        return value;
    }
    const auto after =
        std::ranges::find_if(curve, [life](const CurveKey& key) { return key.time > life; });
    if (after == curve.begin()) {
        return curve.front().value;
    }
    if (after == curve.end()) {
        return curve.back().value;
    }
    const CurveKey& before = *std::prev(after);
    float t = (life - before.time) / (after->time - before.time);
    t = smooth ? t * t * (3.0F - 2.0F * t) : t;
    return before.value + (after->value - before.value) * t;
}

std::span<const ModuleInfo> module_catalogue() { return catalogue; }
const ModuleInfo& info_of(ModuleType type) { return catalogue.at(static_cast<std::size_t>(type)); }

ParticleModule make_module(ModuleType type) {
    ParticleModule module;
    module.type = type;
    for (const InputInfo& input : info_of(type).inputs) {
        module.inputs.push_back(ModuleValue::constant(input.usual));
    }
    return module;
}

ParticlesComponent::ParticlesComponent() : ParticlesComponent(modules_from(SimpleParticles{})) {}

const ParticleModule* ParticlesComponent::find(ModuleType type) const {
    const auto found = std::ranges::find_if(modules, [type](const ParticleModule& module) {
        return module.enabled && module.type == type;
    });
    return found != modules.end() ? &*found : nullptr;
}

ParticleModule* ParticlesComponent::find(ModuleType type) {
    return const_cast<ParticleModule*>(std::as_const(*this).find(type));
}

ParticleModule& ParticlesComponent::add(ParticleModule module) {
    const ModuleGroup group = info_of(module.type).group;
    const auto place = std::ranges::find_if(modules, [group](const ParticleModule& other) {
        return info_of(other.type).group > group;
    });
    return *modules.insert(place, std::move(module));
}

float ParticlesComponent::number(ModuleType type, std::size_t input, float otherwise) const {
    const ParticleModule* module = find(type);
    return module != nullptr && input < module->inputs.size() ? module->inputs[input].value.x
                                                              : otherwise;
}

Status ParticlesComponent::check() const {
    if (modules.size() > max_modules) {
        return make_error(ErrorCode::InvalidArgument, "An emitter can have {} modules at most",
                          max_modules);
    }
    std::array<int, module_type_count> counts{};
    ModuleGroup last = ModuleGroup::Emitter;
    for (const ParticleModule& module : modules) {
        const ModuleInfo& info = info_of(module.type);
        if (info.group < last) {
            return make_error(ErrorCode::InvalidArgument, "\"{}\" has to come before \"{}\"",
                              name_of(info.group), name_of(last));
        }
        last = info.group;
        if (++counts.at(static_cast<std::size_t>(module.type)) > 1 && info.once) {
            return make_error(ErrorCode::InvalidArgument, "An emitter can have only one \"{}\"",
                              info.label);
        }
        if (module.inputs.size() != info.inputs.size() ||
            module.choice >= std::max<std::size_t>(info.choices.size(), 1)) {
            return make_error(ErrorCode::InvalidArgument, "\"{}\" does not have what it needs",
                              info.label);
        }
        for (std::size_t i = 0; i < info.inputs.size(); ++i) {
            NF_RETURN_IF_ERROR(check_value(module.inputs[i], info, info.inputs[i]));
        }
    }
    return {};
}

std::vector<ParticleModule> modules_from(const SimpleParticles& from) {
    using V = ModuleValue;
    std::vector<ParticleModule> stack;
    const auto add = [&stack](ModuleType type, std::vector<ModuleValue> inputs,
                              std::uint8_t choice = 0) -> ParticleModule& {
        ParticleModule module = make_module(type);
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            module.inputs[i] = std::move(inputs[i]);
        }
        module.choice = choice;
        return stack.emplace_back(std::move(module));
    };
    const auto spread = [](float middle, float part) {
        return part > 0.0F ? V::random(middle * (1.0F - part), middle * (1.0F + part))
                           : V::constant(middle);
    };
    add(T::EmitterState, {V::constant(from.duration), V::constant(from.delay)},
        from.repeat ? 0 : 1);
    if (from.rate > 0.0F || from.burst <= 0.0F) {
        add(T::SpawnRate, {V::constant(from.rate)});
    }
    if (from.burst > 0.0F) {
        add(T::SpawnBurst, {V::constant(from.burst)});
    }
    // The size is what it has in the beginning, and the curve is how it changes.
    const float size = from.size_start > 0.0F ? from.size_start : from.size_end;
    ModuleValue life = spread(from.lifetime, from.lifetime_spread);
    life.value.x = std::max(life.value.x, 0.02F);
    life.other.x = std::clamp(life.other.x, 0.02F, 120.0F);
    life.value.y = life.value.z = life.value.x;
    life.other.y = life.other.z = life.other.x;
    ModuleValue sizes = spread(size, from.size_spread);
    sizes.other = {std::min(sizes.other.x, 1000.0F), std::min(sizes.other.y, 1000.0F),
                   std::min(sizes.other.z, 1000.0F)};
    add(T::Initialize,
        {life, sizes, V::constant(Vec3{1.0F, 1.0F, 1.0F}), V::constant(from.opacity)});
    if (length(from.area) > 0.0F) {
        add(T::BoxLocation, {V::constant(from.area)});
    }
    if (from.speed != 0.0F) {
        ModuleValue speed = spread(from.speed, from.speed_spread);
        speed.other = {std::min(speed.other.x, 1000.0F), std::min(speed.other.y, 1000.0F),
                       std::min(speed.other.z, 1000.0F)};
        add(T::ConeVelocity, {speed, V::constant(from.angle)});
    }
    using Look = SimpleParticles::Look;
    if (from.spin > 0.0F || from.look == Look::Smoke) {
        add(T::InitialRotation, {V::random(-180.0F, 180.0F)});
    } else if (from.look == Look::Flame) {
        add(T::InitialRotation, {V::random(-26.0F, 26.0F)});
    }
    if (from.gravity != 0.0F) {
        add(T::Gravity, {V::constant(from.gravity)});
    }
    if (from.drag > 0.0F) {
        add(T::Drag, {V::constant(from.drag)});
    }
    if (from.ground) {
        add(T::Collision, {V::constant(0.0F), V::constant(0.0F), V::constant(1.0F)}, 1);
    }
    if (from.turbulence > 0.0F) {
        add(T::Wobble, {V::constant(from.turbulence)});
    }
    if (from.orbit != 0.0F) {
        add(T::Orbit, {V::constant(from.orbit)});
    }
    if (from.size_start != from.size_end && size > 0.0F) {
        const auto part = [size](float metres) {
            const float scale = std::min(metres / size, 1000.0F);
            return Vec3{scale, scale, scale};
        };
        add(T::SizeOverLife,
            {V::from({{0.0F, part(from.size_start)}, {1.0F, part(from.size_end)}})});
    }
    add(T::ColourOverLife,
        {V::from(
            {{0.0F, from.colour_start}, {0.5F, from.colour_middle}, {1.0F, from.colour_end}})});
    // Neither appears nor vanishes suddenly.
    const Vec3 all{1.0F, 1.0F, 1.0F};
    add(T::OpacityOverLife,
        {V::from(
            {{0.0F, {}}, {from.look == Look::Spark ? 0.02F : 0.12F, all}, {0.55F, all}, {1.0F, {}}},
            true)});
    if (from.spin > 0.0F) {
        add(T::Spin, {V::random(-from.spin, from.spin)});
    } else if (from.look == Look::Smoke) {
        add(T::Spin, {V::random(-17.0F, 17.0F)});
    }
    ParticleModule& sprite =
        add(T::Sprite,
            {V::constant(from.glow), V::constant(from.additive), V::constant(from.stretch),
             V::constant(from.columns), V::constant(from.rows)},
            static_cast<std::uint8_t>(from.look));
    sprite.picture = from.picture;
    return stack;
}

} // namespace nf::scene
