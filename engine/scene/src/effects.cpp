// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/effects.hpp"

#include "nexforge/core/assert.hpp"

#include <string>

namespace nf::scene {
namespace {

using P = SimpleParticles;
using Look = P::Look;

constexpr std::array numbers{
    ParticleNumber{"rate", &P::rate, 0.0F, 20000.0F},
    ParticleNumber{"burst", &P::burst, 0.0F, 20000.0F},
    ParticleNumber{"duration", &P::duration, 0.05F, 3600.0F},
    ParticleNumber{"delay", &P::delay, 0.0F, 3600.0F},
    ParticleNumber{"lifetime", &P::lifetime, 0.02F, 120.0F},
    ParticleNumber{"lifetime_spread", &P::lifetime_spread, 0.0F, 1.0F},
    ParticleNumber{"angle", &P::angle, 0.0F, 180.0F},
    ParticleNumber{"speed", &P::speed, 0.0F, 1000.0F},
    ParticleNumber{"speed_spread", &P::speed_spread, 0.0F, 1.0F},
    ParticleNumber{"gravity", &P::gravity, -1000.0F, 1000.0F},
    ParticleNumber{"drag", &P::drag, 0.0F, 100.0F},
    ParticleNumber{"turbulence", &P::turbulence, 0.0F, 1000.0F},
    ParticleNumber{"orbit", &P::orbit, -3600.0F, 3600.0F},
    ParticleNumber{"size_start", &P::size_start, 0.0F, 1000.0F},
    ParticleNumber{"size_end", &P::size_end, 0.0F, 1000.0F},
    ParticleNumber{"size_spread", &P::size_spread, 0.0F, 1.0F},
    ParticleNumber{"stretch", &P::stretch, 0.0F, 10.0F},
    ParticleNumber{"opacity", &P::opacity, 0.0F, 1.0F},
    ParticleNumber{"glow", &P::glow, 0.0F, 1000.0F},
    ParticleNumber{"additive", &P::additive, 0.0F, 1.0F},
    ParticleNumber{"spin", &P::spin, 0.0F, 3600.0F},
    ParticleNumber{"columns", &P::columns, 1.0F, 64.0F},
    ParticleNumber{"rows", &P::rows, 1.0F, 64.0F},
};
constexpr std::array colours{
    ParticleColour{"colour_start", &P::colour_start},
    ParticleColour{"colour_middle", &P::colour_middle},
    ParticleColour{"colour_end", &P::colour_end},
};

using T = ModuleType;
using V = ModuleValue;

/// A module with these values. Other inputs keep their usual ones.
ParticleModule module(T type, std::vector<V> inputs, std::uint8_t choice = 0) {
    ParticleModule made = make_module(type);
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        made.inputs[i] = std::move(inputs[i]);
    }
    made.choice = choice;
    return made;
}
V one(float value) { return V::constant(value); }

/// Opacity or size that ends softly.
V fading() { return V::from({{0.0F, {1, 1, 1}}, {0.6F, {1, 1, 1}}, {1.0F, {}}}, true); }

constexpr std::uint8_t glow_look = 0;
constexpr std::uint8_t smoke_look = 1;
constexpr std::uint8_t spark_look = 3;

ParticlesComponent rockets() {
    ParticlesComponent p;
    p.modules = {
        module(T::EmitterState, {one(2.0F)}),
        module(T::SpawnRate, {one(1.1F)}),
        module(T::Initialize,
               {V::random(0.95F, 1.2F), one(0.12F), V::constant({1.0F, 0.72F, 0.38F})}),
        module(T::BoxLocation, {V::constant({2.4F, 0.0F, 1.0F})}),
        module(T::ConeVelocity, {V::random(5.0F, 6.2F), one(8.0F)}),
        module(T::Gravity, {one(3.0F)}),
        module(T::Wobble, {one(0.35F)}),
        module(T::Sprite, {one(4.0F), one(1.0F)}, glow_look),
        module(T::Trail, {one(0.45F), one(0.45F), one(1.6F), one(1.0F)}),
    };
    return p;
}

ParticlesComponent stars(const char* rockets) {
    ParticlesComponent p;
    p.modules = {
        module(T::SpawnFromOther, {one(130.0F), one(0.15F)}),
        module(T::Initialize, {V::random(0.9F, 1.7F), V::random(0.06F, 0.10F),
                               V::random({1.0F, 0.16F, 0.30F}, {0.22F, 0.55F, 1.0F})}),
        module(T::SphereLocation, {one(0.05F)}),
        module(T::ConeVelocity, {V::random(3.0F, 3.9F), one(180.0F)}),
        module(T::Gravity, {one(2.2F)}),
        module(T::Drag, {one(1.7F)}),
        module(T::OpacityOverLife, {fading()}),
        module(T::Flicker, {one(0.7F), one(14.0F)}),
        module(T::Sprite, {one(4.0F), one(1.0F)}, glow_look),
        module(T::Trail, {one(0.28F), one(0.6F), one(2.6F), one(1.0F)}),
    };
    p.modules.front().source = rockets;
    return p;
}

/// Turns faster and wider the higher it is.
ParticlesComponent whirl(bool leaves) {
    ParticlesComponent p;
    const float life = leaves ? 3.0F : 3.6F;
    p.modules = {
        module(T::EmitterState, {one(2.0F)}),
        module(T::SpawnRate, {one(leaves ? 40.0F : 190.0F)}),
        module(T::Initialize, {V::random(life * 0.8F, life * 1.2F),
                               leaves ? V::random(0.05F, 0.11F) : V::random(0.45F, 0.8F),
                               leaves ? V::random({0.30F, 0.16F, 0.04F}, {0.12F, 0.20F, 0.05F})
                                      : V::random({0.19F, 0.16F, 0.13F}, {0.30F, 0.26F, 0.22F}),
                               one(leaves ? 1.0F : 0.34F)}),
        module(T::SetValue,
               {V::calculated(
                   std::string("cos(index * 2.4 + age * 7) * (0.25 + age * age * ") +
                   (leaves ? "0.17) * (1 + random * 0.5)" : "0.13) * (0.8 + random * 0.4)") +
                   ", age * 1.35, sin(index * 2.4 + age * 7) * (0.25 + age * age * " +
                   (leaves ? "0.17) * (1 + random * 0.5)" : "0.13) * (0.8 + random * 0.4)"))}),
        module(T::SizeOverLife,
               {leaves ? one(1.0F) : V::from({{0.0F, {1, 1, 1}}, {1.0F, {2, 2, 2}}})}),
        module(T::OpacityOverLife,
               {V::from({{0.0F, {}}, {0.15F, {1, 1, 1}}, {0.6F, {1, 1, 1}}, {1.0F, {}}}, true)}),
        module(T::Spin, {V::random(-160.0F, 160.0F)}),
        module(T::Sprite, {one(0.0F), one(0.0F)}, leaves ? glow_look : smoke_look),
    };
    return p;
}

ParticlesComponent portal_ring() {
    ParticlesComponent p;
    p.modules = {
        module(T::EmitterState, {one(2.0F)}),
        module(T::SpawnRate, {one(420.0F)}),
        module(T::Initialize, {V::random(0.5F, 1.1F), V::random(0.03F, 0.08F),
                               V::random({0.15F, 0.45F, 1.0F}, {0.55F, 0.20F, 1.0F})}),
        module(T::RingLocation, {one(1.1F), one(0.14F)}),
        module(T::Vortex, {one(5.0F), one(2.0F)}),
        module(T::CurlNoise, {one(2.0F), one(0.5F)}),
        module(T::Orbit, {one(110.0F)}),
        module(T::OpacityOverLife, {fading()}),
        module(T::Sprite, {one(3.0F), one(1.0F), one(0.04F)}, spark_look),
        module(T::Trail, {one(0.16F), one(0.7F), one(2.2F), one(1.0F)}),
    };
    return p;
}

ParticlesComponent portal_inside() {
    ParticlesComponent p;
    p.modules = {
        module(T::EmitterState, {one(2.0F)}),
        module(T::SpawnRate, {one(34.0F)}),
        module(T::Initialize,
               {one(1.6F), V::random(0.7F, 1.1F),
                V::random({0.05F, 0.10F, 0.45F}, {0.20F, 0.04F, 0.50F}), one(0.30F)}),
        module(T::RingLocation, {V::random(0.2F, 0.7F), one(0.05F)}),
        module(T::InitialRotation, {V::random(-180.0F, 180.0F)}),
        module(T::Orbit, {one(-80.0F)}),
        module(T::OpacityOverLife, {V::from({{0.0F, {}}, {0.4F, {1, 1, 1}}, {1.0F, {}}}, true)}),
        module(T::Spin, {V::random(-90.0F, 90.0F)}),
        module(T::Sprite, {one(1.2F), one(1.0F)}, smoke_look),
    };
    return p;
}

P flames() {
    P p;
    p.look = Look::Flame;
    p.rate = 55.0F;
    p.lifetime = 0.95F;
    p.area = {0.45F, 0.05F, 0.45F};
    p.angle = 9.0F;
    p.speed = 1.3F;
    p.gravity = -0.9F;
    p.turbulence = 0.35F;
    p.size_start = 0.62F;
    p.size_end = 0.18F;
    p.colour_start = {1.0F, 0.42F, 0.08F};
    p.colour_middle = {1.0F, 0.22F, 0.03F};
    p.colour_end = {0.55F, 0.05F, 0.01F};
    p.glow = 1.0F;
    p.opacity = 0.55F;
    p.ground = true;
    return p;
}

P smoke() {
    P p;
    p.look = Look::Smoke;
    p.rate = 14.0F;
    p.lifetime = 4.5F;
    p.area = {0.35F, 0.1F, 0.35F};
    p.angle = 12.0F;
    p.speed = 0.9F;
    p.gravity = -0.25F;
    p.drag = 0.25F;
    p.turbulence = 0.25F;
    p.size_start = 0.5F;
    p.size_end = 2.4F;
    p.colour_start = {0.10F, 0.10F, 0.10F};
    p.colour_middle = {0.16F, 0.16F, 0.17F};
    p.colour_end = {0.24F, 0.24F, 0.26F};
    p.opacity = 0.38F;
    p.glow = 0.0F;
    p.additive = 0.0F;
    p.ground = true;
    return p;
}

P sparks() {
    P p;
    p.look = Look::Spark;
    p.rate = 140.0F;
    p.lifetime = 1.0F;
    p.lifetime_spread = 0.5F;
    p.area = {0.04F, 0.04F, 0.04F};
    p.angle = 38.0F;
    p.speed = 5.0F;
    p.speed_spread = 0.5F;
    p.gravity = 9.8F;
    p.drag = 0.3F;
    p.size_start = 0.035F;
    p.size_end = 0.012F;
    p.stretch = 0.035F;
    p.colour_start = {1.0F, 0.85F, 0.55F};
    p.colour_middle = {1.0F, 0.50F, 0.12F};
    p.colour_end = {0.9F, 0.15F, 0.02F};
    p.glow = 3.0F;
    p.ground = true;
    return p;
}

P once_in(P p, float burst, float duration) {
    p.rate = 0.0F;
    p.burst = burst;
    p.duration = duration;
    return p;
}

struct Part {
    const char* name;
    Components components;
    Transform place;
};

Components with(ParticlesComponent particles) {
    Components components;
    components.particles = std::move(particles);
    return components;
}

/// What lies flat stands up, above the ground.
const Transform upright{
    {0.0F, 1.35F, 0.0F}, axis_angle({1.0F, 0.0F, 0.0F}, radians(90.0F)), {1, 1, 1}};

Components with(const P& particles) {
    Components components;
    components.particles.emplace(modules_from(particles));
    return components;
}

std::vector<Part> explosion() {
    constexpr float period = 4.0F;
    P flash = once_in({}, 1.0F, period);
    flash.lifetime = 0.22F;
    flash.lifetime_spread = 0.0F;
    flash.speed = 0.0F;
    flash.size_start = 5.0F;
    flash.size_end = 8.0F;
    flash.size_spread = 0.0F;
    flash.colour_start = {1.0F, 0.85F, 0.6F};
    flash.colour_middle = {1.0F, 0.6F, 0.25F};
    flash.colour_end = {1.0F, 0.3F, 0.08F};
    flash.glow = 2.0F;

    P fire = once_in(flames(), 90.0F, period);
    fire.lifetime = 0.95F;
    fire.lifetime_spread = 0.45F;
    fire.area = {0.5F, 0.5F, 0.5F};
    fire.angle = 180.0F;
    fire.speed = 6.5F;
    fire.speed_spread = 0.7F;
    fire.drag = 3.2F;
    fire.gravity = -1.5F;
    fire.size_start = 0.9F;
    fire.size_end = 2.2F;
    fire.colour_start = {1.0F, 0.55F, 0.16F};
    fire.colour_middle = {1.0F, 0.20F, 0.03F};
    fire.colour_end = {0.12F, 0.03F, 0.01F};
    fire.glow = 1.5F;
    fire.additive = 0.55F; // Also covers, or it would look pink against a bright sky.
    fire.opacity = 0.75F;

    P dust = once_in(smoke(), 45.0F, period);
    dust.delay = 0.12F;
    dust.lifetime = 2.8F;
    dust.area = {1.0F, 0.8F, 1.0F};
    dust.angle = 180.0F;
    dust.speed = 4.0F;
    dust.speed_spread = 0.6F;
    dust.drag = 2.4F;
    dust.gravity = -0.5F;
    dust.size_start = 1.0F;
    dust.size_end = 3.4F;
    dust.colour_start = {0.05F, 0.045F, 0.04F};
    dust.colour_middle = {0.10F, 0.095F, 0.09F};
    dust.opacity = 0.55F;

    P splinters = once_in(sparks(), 160.0F, period);
    splinters.lifetime = 1.5F;
    splinters.angle = 95.0F;
    splinters.speed = 11.0F;
    splinters.drag = 0.8F;
    splinters.size_start = 0.07F;
    splinters.size_end = 0.02F;

    const Transform up{{0.0F, 0.8F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}};
    return {{"Smoke", with(dust), up},
            {"Fireball", with(fire), up},
            {"Splinters", with(splinters), up},
            {"Flash", with(flash), up}};
}

std::vector<Part> parts_of(Effect effect) {
    const Transform middle;
    switch (effect) {
    case Effect::Fire: {
        P haze = smoke();
        haze.rate = 7.0F;
        haze.lifetime = 3.5F;
        haze.opacity = 0.22F;
        haze.size_start = 0.4F;
        haze.size_end = 1.7F;
        P embers = sparks();
        embers.rate = 14.0F;
        embers.lifetime = 1.9F;
        embers.area = {0.4F, 0.1F, 0.4F};
        embers.angle = 25.0F;
        embers.speed = 1.6F;
        embers.gravity = -0.4F;
        embers.turbulence = 0.7F;
        embers.size_start = 0.03F;
        embers.stretch = 0.0F;
        Components light;
        light.light = LightComponent{LightComponent::Type::Point, {1.0F, 0.42F, 0.13F}, 1.5F};
        return {{"Smoke", with(haze), {{0.0F, 1.0F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}},
                {"Flames", with(flames()), middle},
                {"Embers", with(embers), {{0.0F, 0.3F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}},
                {"Glow", light, {{0.0F, 0.7F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}}};
    }
    case Effect::Explosion:
        return explosion();
    case Effect::Smoke:
        return {{"Smoke", with(smoke()), middle}};
    case Effect::Sparks:
        return {{"Sparks", with(sparks()), middle}};
    case Effect::Fountain: {
        P water;
        water.look = Look::Drop;
        water.rate = 1300.0F;
        water.lifetime = 1.35F;
        water.lifetime_spread = 0.05F;
        water.area = {0.06F, 0.0F, 0.06F};
        water.angle = 11.0F;
        water.speed = 6.0F;
        water.speed_spread = 0.08F;
        water.gravity = 9.8F;
        water.drag = 0.1F;
        water.size_start = 0.05F;
        water.size_end = 0.09F;
        water.stretch = 0.02F;
        water.colour_start = {0.50F, 0.68F, 0.80F};
        water.colour_middle = {0.55F, 0.72F, 0.84F};
        water.colour_end = {0.70F, 0.82F, 0.90F};
        water.opacity = 0.85F;
        water.glow = 0.0F;
        water.additive = 0.15F;
        water.ground = true;
        return {{"Water", with(water), middle}};
    }
    case Effect::Rain: {
        P rain;
        rain.look = Look::Drop;
        rain.rate = 2600.0F;
        rain.lifetime = 0.95F;
        rain.lifetime_spread = 0.0F;
        rain.area = {16.0F, 0.5F, 16.0F};
        rain.angle = 1.0F;
        rain.speed = 10.0F;
        rain.speed_spread = 0.12F;
        rain.size_start = 0.024F;
        rain.size_end = 0.024F;
        rain.stretch = 0.045F;
        rain.colour_start = rain.colour_middle = rain.colour_end = {0.80F, 0.86F, 0.94F};
        rain.opacity = 0.80F;
        rain.glow = 0.0F;
        rain.additive = 0.2F;
        rain.ground = true;
        // Turned over, so that it comes down.
        return {{"Rain",
                 with(rain),
                 {{0.0F, 9.0F, 0.0F},
                  axis_angle({1.0F, 0.0F, 0.0F}, radians(180.0F)),
                  {1.0F, 1.0F, 1.0F}}}};
    }
    case Effect::Snow: {
        P snow;
        snow.look = Look::Drop;
        snow.rate = 260.0F;
        snow.lifetime = 8.0F;
        snow.lifetime_spread = 0.1F;
        snow.area = {16.0F, 0.5F, 16.0F};
        snow.angle = 12.0F;
        snow.speed = 1.15F;
        snow.turbulence = 0.5F;
        snow.size_start = 0.05F;
        snow.size_end = 0.05F;
        snow.size_spread = 0.5F;
        snow.colour_start = snow.colour_middle = snow.colour_end = {0.92F, 0.94F, 0.97F};
        snow.opacity = 0.9F;
        snow.glow = 0.0F;
        snow.additive = 0.0F;
        snow.ground = true;
        return {{"Snow",
                 with(snow),
                 {{0.0F, 7.0F, 0.0F},
                  axis_angle({1.0F, 0.0F, 0.0F}, radians(180.0F)),
                  {1.0F, 1.0F, 1.0F}}}};
    }
    case Effect::Magic: {
        P dust;
        dust.rate = 160.0F;
        dust.lifetime = 2.2F;
        dust.area = {1.7F, 0.1F, 1.7F};
        dust.angle = 5.0F;
        dust.speed = 0.9F;
        dust.orbit = 150.0F;
        dust.turbulence = 0.2F;
        dust.size_start = 0.13F;
        dust.size_end = 0.02F;
        dust.colour_start = {0.05F, 0.55F, 1.0F};
        dust.colour_middle = {0.30F, 0.08F, 1.0F};
        dust.colour_end = {1.0F, 0.05F, 0.65F};
        dust.glow = 1.2F;
        dust.additive = 0.35F; // More would turn white in daylight.
        return {{"Magic", with(dust), middle}};
    }
    case Effect::Fireflies: {
        P flies;
        flies.rate = 9.0F;
        flies.lifetime = 5.0F;
        flies.area = {7.0F, 1.6F, 7.0F};
        flies.angle = 180.0F;
        flies.speed = 0.15F;
        flies.turbulence = 0.6F;
        flies.size_start = 0.09F;
        flies.size_end = 0.09F;
        flies.colour_start = flies.colour_middle = flies.colour_end = {0.75F, 1.0F, 0.25F};
        flies.glow = 1.8F;
        return {{"Fireflies", with(flies), {{0.0F, 1.1F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}}};
    }
    case Effect::Fireworks:
        return {{"Rockets", with(rockets()), {}}, {"Stars", with(stars("Rockets")), {}}};
    case Effect::Tornado:
        return {{"Dust", with(whirl(false)), {}}, {"Leaves", with(whirl(true)), {}}};
    case Effect::Portal:
        return {{"Ring", with(portal_ring()), upright}, {"Inside", with(portal_inside()), upright}};
    }
    panic("this effect has no parts");
}

} // namespace

std::span<const ParticleNumber> particle_numbers() { return numbers; }
std::span<const ParticleColour> particle_colours() { return colours; }

const char* name_of(Effect effect) {
    static constexpr std::array names{"Fire",      "Explosion", "Smoke",   "Sparks",
                                      "Fountain",  "Rain",      "Snow",    "Magic",
                                      "Fireflies", "Fireworks", "Tornado", "Portal"};
    static_assert(names.size() == all_effects.size());
    return names.at(static_cast<std::size_t>(effect));
}

Entity add_effect(Scene& scene, Effect effect, Vec3 place) {
    const Entity group = scene.create(name_of(effect));
    Status status = scene.set_local(group, {place, {}, {1.0F, 1.0F, 1.0F}});
    for (const Part& part : parts_of(effect)) {
        const Entity entity = scene.create(part.name, group);
        for (const Status& result :
             {scene.set_local(entity, part.place), scene.set_components(entity, part.components)}) {
            status = status ? result : status;
        }
    }
    NF_VERIFY(status.ok(), "the parts of an effect are valid");
    return group;
}

std::vector<EffectEmitter> emitters_of(Effect effect) {
    std::vector<EffectEmitter> emitters;
    for (const Part& part : parts_of(effect)) {
        if (part.components.particles) {
            emitters.push_back({part.name, *part.components.particles, part.place});
        }
    }
    return emitters;
}

Entity add_empty_effect(Scene& scene) {
    const Entity group = scene.create("New Effect");
    const Entity emitter = scene.create("Emitter", group);
    Components components;
    components.particles.emplace();
    const Status status = scene.set_components(emitter, components);
    NF_VERIFY(status.ok(), "the usual settings are valid");
    return group;
}

std::vector<Entity> emitters_in(const Scene& scene, Entity effect) {
    std::vector<Entity> emitters;
    if (scene.components(effect).particles) {
        emitters.push_back(effect);
    }
    for (const Entity child : scene.children(effect)) {
        if (scene.components(child).particles) {
            emitters.push_back(child);
        }
    }
    return emitters;
}

Entity effect_around(const Scene& scene, Entity entity) {
    Entity found;
    for (Entity e = entity; e != Entity{}; e = scene.parent(e)) {
        if (!emitters_in(scene, e).empty()) {
            found = e;
        }
    }
    return found;
}

Status check_effect(const Scene& scene) {
    if (scene.children({}).size() != 1) {
        return make_error(ErrorCode::InvalidArgument,
                          "An effect has to have exactly one entity at the top level");
    }
    return {};
}

} // namespace nf::scene
