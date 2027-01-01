// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "particle.glsl"

// Makes a square that faces the viewer out of each particle, or a band along its trail.

layout(set = 3, binding = 0, std430) readonly buffer Points { vec4 particle_points[]; };

layout(location = 0) out vec2 out_point;
layout(location = 1) out vec3 out_position;
layout(location = 2) flat out vec4 out_colour; // w is the opacity.
layout(location = 3) flat out vec4 out_random; // xy anywhere in the noise, age from 0 to 1, size.
layout(location = 4) flat out vec3 out_right;
layout(location = 5) flat out vec3 out_up;
layout(location = 6) out float out_shown;

void vanish() {
    gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
    out_point = vec2(0.0);
    out_position = vec3(0.0);
    out_colour = vec4(0.0);
    out_random = vec4(0.0);
    out_right = vec3(0.0);
    out_up = vec3(0.0);
    out_shown = 0.0;
}

vec3 towards_eye(View view, vec3 position) {
    return view.eye.w > 0.5 ? normalize(view.eye.xyz - position) : view.eye.xyz;
}

void main() {
    const Emitter e = emitters[constants.emitter_index];
    const View view = views[constants.view_index];
    const uint place = e.places.x + uint(gl_InstanceIndex) * e.places.y;
    const vec4 first = particle_points[place];
    if (first.w < 0.0) {
        vanish();
        return;
    }
    const float size = first.w;
    vec3 position = first.xyz;
    out_colour = particle_points[place + 1u];
    const vec4 moving = particle_points[place + 2u];
    const vec4 about = particle_points[place + 3u];
    out_random = vec4(about.xyz, size);

    if (constants.is_trail != 0u) {
        const uint last = e.sizes.w - 1u;
        const uint k = uint(gl_VertexIndex) >> 1u;
        const float side = (gl_VertexIndex & 1) == 0 ? -1.0 : 1.0;
        const uint points = place + points_per_particle;
        const vec4 here = particle_points[points + k];
        const vec3 along = particle_points[points + (k == 0u ? 0u : k - 1u)].xyz -
                           particle_points[points + min(k + 1u, last)].xyz;
        const vec3 to_eye = towards_eye(view, here.xyz);
        vec3 right = cross(along, to_eye);
        right = dot(right, right) > 1e-12 ? normalize(right) : vec3(0.0);
        const float part = float(k) / float(last);
        out_point = vec2(side, 0.0);
        out_position = here.xyz + right * (side * 0.5 * size * e.trail.y * (1.0 - part * 0.8));
        out_right = right;
        out_up = to_eye;
        out_shown = 1.0 - part;
        gl_Position = view.clip_from_world * vec4(out_position, 1.0);
        return;
    }

    const vec2 corner = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1),
                               vec2(-1, 1))[gl_VertexIndex];
    const vec3 to_eye = towards_eye(view, position);
    vec3 right = cross(abs(to_eye.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0), to_eye);
    if (dot(view.rays[0].xyz, view.rays[0].xyz) > 0.0) {
        right = view.rays[0].xyz - to_eye * dot(view.rays[0].xyz, to_eye);
    }
    right = normalize(right);
    vec3 up = cross(to_eye, right);
    vec2 half_size = vec2(size * 0.5);
    const vec3 seen = moving.xyz - to_eye * dot(moving.xyz, to_eye);
    if (e.sprite.z > 0.0 && dot(seen, seen) > 1e-6) {
        // Long, like something fast on a photo.
        up = normalize(seen);
        right = cross(up, to_eye);
        half_size.y += length(seen) * e.sprite.z * 0.5;
    } else {
        const vec3 old_right = right;
        right = right * cos(moving.w) + up * sin(moving.w);
        up = up * cos(moving.w) - old_right * sin(moving.w);
    }
    position += right * (corner.x * half_size.x) + up * (corner.y * half_size.y);
    gl_Position = view.clip_from_world * vec4(position, 1.0);
    out_point = corner;
    out_position = position;
    out_right = right;
    out_up = up;
    out_shown = 1.0;
}
