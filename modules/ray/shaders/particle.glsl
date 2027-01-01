// What a Nex particle emitter is. Must match EmitterData in scene_buffers.hpp.
struct Emitter {
    mat4 world;
    uvec4 program; // Where its operations begin in particle_data, and how many of each kind.
    vec4 clock;    // Seconds of one step, longest life, seconds since it began, 1 to fade at the ground.
    uvec4 sizes;   // Steps, where its random numbers begin, particles, points of a trail.
    uvec4 places;  // Where its points begin in particle_points, how many each has, where its rows
                   // begin in particle_data, and how many there are.
    uvec4 source;  // The number of another emitter + 1 or 0, 1 for along its way, new ones for each.
    vec4 inherit;  // Seconds between two along the way, and how much of the speed they keep.
    vec4 sprite;   // Glow, how much light is added, stretch, height of the ground.
    uvec4 look;    // What it looks like, columns, rows.
    vec4 trail;    // Length, width, glow, how much light is added.
};

const uint look_glow = 0;
const uint look_smoke = 1;
const uint look_flame = 2;
const uint look_spark = 3;
const uint look_drop = 4;
const uint look_picture = 5;

layout(set = 0, binding = 4, std430) readonly buffer Emitters { Emitter emitters[]; };
// Operations, rows of particles, curves and formulas of all emitters.
layout(set = 0, binding = 8, std430) readonly buffer ParticleData { vec4 particle_data[]; };

// The results of particles.comp. Each particle has four, and then the points of its trail.
//   0: place in the world and size. Below 0, it is not there.
//   1: colour and opacity.
//   2: velocity in the world, and angle.
//   3: two random numbers, and its age from 0 to 1.
const uint points_per_particle = 4;

layout(push_constant) uniform Constants {
    uint view_index;
    uint emitter_index;
    uint is_trail;
} constants;
