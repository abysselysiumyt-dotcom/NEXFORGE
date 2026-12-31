// What a Nex particle emitter is. Must match EmitterData in scene_buffers.hpp.
struct Emitter {
    mat4 world;
    vec4 area;          // The size of where particles begin. w is the angle of the cone.
    vec4 motion;        // Speed, how much it differs, gravity, drag.
    vec4 swirl;         // Turbulence, orbit in radians per second, stretch, lands on the ground.
    vec4 size;          // At first, at last, how much it differs. w is the opacity.
    vec4 colour_start;  // w is the glow.
    vec4 colour_middle; // w is how much light is added instead of covering what is behind.
    vec4 colour_end;    // w is how much the life differs.
    vec4 time;          // Life, age of the newest one, time between two, age of the last burst.
    vec4 burst;         // Time between two bursts, spin in radians per second.
    uvec4 counts;       // In the stream, number of its newest, in a burst, number of the last burst.
    uvec4 look;         // What it looks like, where its random numbers begin, columns, rows.
};

const uint look_glow = 0;
const uint look_smoke = 1;
const uint look_flame = 2;
const uint look_spark = 3;
const uint look_drop = 4;
const uint look_picture = 5;

layout(set = 0, binding = 4, std430) readonly buffer Emitters { Emitter emitters[]; };
// The second push constant is the number of the emitter here.
