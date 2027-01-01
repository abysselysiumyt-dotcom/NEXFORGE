// Water, shared by its shaders. Include scene.glsl first.
// Must match WaterData in scene_buffers.hpp.

const uint wave_count = 24;
const uint tall_wave_count = 12; // So many move the surface, see water_at() in the engine.

struct Water {
    vec4 centre; // Of the surface. w is the depth.
    vec4 area;   // Where its X axis points to, along X and Z, and half of its size.
    vec4 colour; // Of deep water. w is the clarity in metres.
    vec4 look;   // Foam, pinch, the height of waves, and how clear the pattern of light below is.
    vec4 grid;   // The size of cells near the camera, how fast they grow, and its middle.
    vec2 ripple_size;
    uint ripple_first;
    uint mirror_steps;
    uvec4 counts; // Cells of the grid, 1 if endless, and the columns and rows of ripples.
    vec4 waves[wave_count]; // Radians per metre along X and Z, height, and phase.
};
layout(set = 0, binding = 6, std430) readonly buffer Waters { Water waters[]; };
layout(set = 0, binding = 7, std430) readonly buffer RipplePoints { vec4 ripple_points[]; };

layout(push_constant) uniform Constants {
    uint view_index;
    uint water_index;
} constants;

vec2 to_local(Water water, vec2 world) {
    const vec2 p = world - water.centre.xz;
    return vec2(p.x * water.area.x + p.y * water.area.y, p.y * water.area.x - p.x * water.area.y);
}

vec2 turn_to_world(Water water, vec2 p) {
    return vec2(p.x * water.area.x - p.y * water.area.y, p.x * water.area.y + p.y * water.area.x);
}

// Height, slopes along X and Z of the world, and foam.
vec4 ripple_at(Water water, vec2 local) {
    const uvec2 size = water.counts.zw;
    if (size.x == 0u) {
        return vec4(0.0);
    }
    const vec2 part = local / water.ripple_size * 0.5 + 0.5;
    if (any(lessThan(part, vec2(0.0))) || any(greaterThan(part, vec2(1.0)))) {
        return vec4(0.0);
    }
    const vec2 place = clamp(part * vec2(size) - 0.5, vec2(0.0), vec2(size) - 1.0);
    const uvec2 a = uvec2(place);
    const uvec2 b = min(a + 1u, size - 1u);
    const vec2 f = smoothstep(0.0, 1.0, place - vec2(a));
    const uint first = water.ripple_first;
    const vec4 found =
        mix(mix(ripple_points[first + a.y * size.x + a.x], ripple_points[first + a.y * size.x + b.x], f.x),
            mix(ripple_points[first + b.y * size.x + a.x], ripple_points[first + b.y * size.x + b.x], f.x), f.y);
    return vec4(found.x, turn_to_world(water, found.yz), found.w);
}
