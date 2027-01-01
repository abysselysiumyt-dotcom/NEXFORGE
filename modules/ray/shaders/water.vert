// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "water.glsl"

// The surface is a grid whose cells get larger with the distance from the camera. Each instance
// is a row of it. Water with an end has four sides and a bottom after that.

layout(location = 0) out vec3 out_position;
layout(location = 1) out vec2 out_rest; // Where it is without waves.
layout(location = 2) flat out uint out_side;

float line(Water water, uint i) {
    const float u = float(i) / float(water.counts.x) * 2.0 - 1.0;
    return water.grid.x * sinh(water.grid.y * u);
}

void main() {
    const Water water = waters[constants.water_index];
    const View view = views[constants.view_index];
    const uint cells = water.counts.x;
    const uint along = uint(gl_VertexIndex) >> 1u;
    const uint other = uint(gl_VertexIndex) & 1u;
    const uint side = uint(gl_InstanceIndex) < cells ? 0u : uint(gl_InstanceIndex) - cells + 1u;
    const vec2 half_size = water.area.zw;

    vec2 local;
    bool low = false;
    if (side == 0u) {
        local.x = line(water, along);
        local.y = line(water, uint(gl_InstanceIndex) + other);
        local += water.grid.zw;
    } else if (side < 5u) {
        low = other == 1u;
        const bool along_x = side < 3u;
        const float far_side = (side & 1u) == 1u ? 1.0 : -1.0;
        const float place = line(water, along);
        local = along_x ? vec2(place + water.grid.z, far_side * half_size.y)
                        : vec2(far_side * half_size.x, place + water.grid.w);
    } else {
        low = true;
        local = vec2(along == 0u ? -1.0 : 1.0, other == 0u ? -1.0 : 1.0) * half_size;
    }
    float still = 1.0;
    if (water.counts.y == 0u) {
        local = clamp(local, -half_size, half_size);
        // At its edge, water only goes up and down, or else there would be gaps.
        const vec2 left = half_size - abs(local);
        still = clamp(min(left.x, left.y) / max(water.look.z * 1.5, 1e-3), 0.0, 1.0);
    }
    const vec2 rest = water.centre.xz + turn_to_world(water, local);
    vec3 position = vec3(rest.x, water.centre.y, rest.y);
    if (low) {
        position.y -= water.centre.w;
    } else {
        // Waves that are too short for the cells would only flicker.
        const vec2 away = local - water.grid.zw;
        const float size = water.grid.y * 2.0 / float(water.counts.x) *
                           sqrt(water.grid.x * water.grid.x +
                                max(away.x * away.x, away.y * away.y));
        for (uint i = 0u; i < tall_wave_count; ++i) {
            const vec4 wave = water.waves[i];
            const float k = length(wave.xy);
            const float seen = smoothstep(2.5, 6.0, 6.2831853 / (k * size));
            if (seen <= 0.0) {
                break; // The others are shorter still.
            }
            const float angle = dot(wave.xy, rest) + wave.w;
            position.y += wave.z * seen * cos(angle);
            position.xz -= wave.xy / k * (water.look.y * wave.z * seen * sin(angle) * still);
        }
        position.y += ripple_at(water, local).x;
    }
    out_position = position;
    out_rest = rest;
    out_side = side;
    gl_Position = view.clip_from_world * vec4(position, 1.0);
}
