// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "water.glsl"

// Covers the whole picture if the camera is in the water, and nothing otherwise.

layout(location = 0) out vec2 out_point;

bool inside(Water water, View view) {
    if (view.eye.w < 0.5) {
        return false;
    }
    const vec3 eye = view.eye.xyz;
    const vec2 local = to_local(water, eye.xz);
    if (water.counts.y == 0u && (any(greaterThan(abs(local), water.area.zw)) ||
                                 eye.y < water.centre.y - water.centre.w)) {
        return false;
    }
    // Water at a place comes from beside it. See water_at() in the engine.
    vec2 from = eye.xz;
    float height = 0.0;
    for (int step = 0; step < 4; ++step) {
        vec2 moved = vec2(0.0);
        height = 0.0;
        for (uint i = 0u; i < tall_wave_count; ++i) {
            const vec4 wave = water.waves[i];
            const float angle = dot(wave.xy, from) + wave.w;
            height += wave.z * cos(angle);
            moved -= normalize(wave.xy) * (water.look.y * wave.z * sin(angle));
        }
        from = eye.xz - moved;
    }
    return eye.y < water.centre.y + height + ripple_at(water, local).x;
}

void main() {
    out_point = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0);
    gl_Position = inside(waters[constants.water_index], views[constants.view_index])
                      ? vec4(out_point, 0.5, 1.0)
                      : vec4(0.0, 0.0, 0.5, 1.0);
}
