// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#include "particle.glsl"

// Works out where each particle is from its age alone. Nothing is remembered from frame to
// frame, so any time can be shown at once, and the CPU has nothing to do for single particles.

layout(location = 0) out vec2 out_point;
layout(location = 1) out vec3 out_position;
layout(location = 2) flat out vec4 out_colour; // w is the opacity.
layout(location = 3) flat out vec4 out_random; // xy anywhere in the noise, age from 0 to 1, size.
layout(location = 4) flat out vec3 out_right;
layout(location = 5) flat out vec3 out_up;

// "PCG3D" by Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020.
vec3 random(uvec3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return vec3(v >> 8u) / 16777216.0;
}

void vanish() {
    gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
    out_point = vec2(0.0);
    out_position = vec3(0.0);
    out_colour = vec4(0.0);
    out_random = vec4(0.0);
    out_right = vec3(0.0);
    out_up = vec3(0.0);
}

void main() {
    const Emitter e = emitters[constants.cascade];
    const View view = views[constants.view_index];
    const vec2 corner = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1),
                               vec2(-1, 1))[gl_VertexIndex];

    // Which particle this is, and how old.
    uint i = uint(gl_InstanceIndex);
    uvec3 name;
    float age;
    if (i < e.counts.x) {
        name = uvec3(e.counts.y - i, 0u, e.look.y);
        age = e.time.y + float(i) * e.time.z;
    } else {
        i -= e.counts.x;
        const uint back = i / e.counts.z;
        name = uvec3(i % e.counts.z, e.counts.w - back + 1u, e.look.y);
        age = e.time.w + float(back) * e.burst.x;
    }
    const vec3 r1 = random(name);
    const vec3 r2 = random(name + uvec3(0u, 0u, 7919u));
    const vec3 r3 = random(name + uvec3(0u, 0u, 104729u));
    const vec3 r4 = random(name + uvec3(0u, 0u, 1299709u));
    const float life = e.time.x * (1.0 + e.colour_end.w * (r1.x * 2.0 - 1.0));
    if (age < 0.0 || age >= life) {
        vanish();
        return;
    }
    const float part = age / life;

    // The emitter's directions without its size, and its size.
    const vec3 lengths = vec3(length(e.world[0].xyz), length(e.world[1].xyz), length(e.world[2].xyz));
    const float scale = (lengths.x + lengths.y + lengths.z) / 3.0;
    const mat3 turn = mat3(e.world[0].xyz / max(lengths.x, 1e-6), e.world[1].xyz / max(lengths.y, 1e-6),
                           e.world[2].xyz / max(lengths.z, 1e-6));

    // Within a cone around the emitter's own Y axis, evenly.
    const float height = mix(1.0, cos(e.area.w), r2.x);
    const float around = r2.y * 6.2831853;
    const float wide = sqrt(max(1.0 - height * height, 0.0));
    const float speed = e.motion.x * (1.0 + e.motion.y * (r2.z * 2.0 - 1.0));
    vec3 way = vec3(cos(around) * wide, height, sin(around) * wide) * speed;

    // The air slows it down: v' = g - k v has these solutions.
    const float k = e.motion.w;
    const float left = exp(-k * age);
    const float reach = k > 1e-3 ? (1.0 - left) / k : age;
    const float fall = k > 1e-3 ? (age - reach) / k : 0.5 * age * age;
    const vec3 down = vec3(0.0, -e.motion.z, 0.0);

    // Each one wobbles in its own way, and ends where it would have been without on average.
    const vec3 often = 1.5 + 3.0 * r3;
    const vec3 phase = r4 * 6.2831853;
    const vec3 wobble = e.swirl.x * (sin(age * often + phase) - sin(phase)) / often;

    vec3 begin = (r3 - 0.5) * e.area.xyz;
    vec3 along = way * reach + wobble;
    vec3 velocity = way * left + e.swirl.x * cos(age * often + phase);
    const float turned = e.swirl.y * age;
    const mat2 circle = mat2(cos(turned), sin(turned), -sin(turned), cos(turned));
    begin.xz = circle * begin.xz;
    along.xz = circle * along.xz;
    velocity.xz = circle * velocity.xz;
    velocity += e.swirl.y * vec3(-begin.z - along.z, 0.0, begin.x + along.x);

    vec3 position = (e.world * vec4(begin, 1.0)).xyz + (turn * along + down * fall) * scale;
    velocity = (turn * velocity + down * reach) * scale;
    const float size =
        max(mix(e.size.x, e.size.y, part) * (1.0 + e.size.z * (r1.y * 2.0 - 1.0)), 0.0) * scale;
    if (e.swirl.w > 0.5 && position.y < size * 0.5) {
        position.y = size * 0.5; // It landed.
        velocity = vec3(0.0);
    }

    // A square that faces the viewer.
    const vec3 to_eye = view.eye.w > 0.5 ? normalize(view.eye.xyz - position) : view.eye.xyz;
    vec3 right = cross(abs(to_eye.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0), to_eye);
    if (dot(view.rays[0].xyz, view.rays[0].xyz) > 0.0) {
        right = view.rays[0].xyz - to_eye * dot(view.rays[0].xyz, to_eye);
    }
    right = normalize(right);
    vec3 up = cross(to_eye, right);
    vec2 half_size = vec2(size * 0.5);
    const vec3 seen = velocity - to_eye * dot(velocity, to_eye);
    if (e.swirl.z > 0.0 && dot(seen, seen) > 1e-6) {
        // Long, like something fast on a photo.
        up = normalize(seen);
        right = cross(up, to_eye);
        half_size.y += length(seen) * e.swirl.z * 0.5;
    } else {
        // Flames stay upright. Smoke can be any way round, and turns slowly.
        const float most = e.look.x == look_smoke ? 3.14159 : e.look.x == look_flame ? 0.45 : 0.0;
        float angle = (r4.x * 2.0 - 1.0) * most + (r4.y - 0.5) * age * min(most, 0.6);
        if (e.burst.y != 0.0) {
            angle = (r4.x * 2.0 - 1.0) * (3.14159 + e.burst.y * age);
        }
        const vec3 old_right = right;
        right = right * cos(angle) + up * sin(angle);
        up = up * cos(angle) - old_right * sin(angle);
    }
    position += right * (corner.x * half_size.x) + up * (corner.y * half_size.y);
    gl_Position = view.clip_from_world * vec4(position, 1.0);

    // Neither appears nor vanishes suddenly.
    const float shown = smoothstep(0.0, e.look.x == look_spark ? 0.02 : 0.12, part) *
                        (1.0 - smoothstep(0.55, 1.0, part));
    out_colour.rgb = part < 0.5 ? mix(e.colour_start.rgb, e.colour_middle.rgb, part * 2.0)
                                : mix(e.colour_middle.rgb, e.colour_end.rgb, part * 2.0 - 1.0);
    out_colour.a = e.size.w * shown;
    out_random = vec4(r4.yz * 64.0, part, size);
    out_point = corner;
    out_position = position;
    out_right = right;
    out_up = up;
}
