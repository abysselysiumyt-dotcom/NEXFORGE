// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "particle.glsl"
#define ENVIRONMENT_SET 1
#include "environment.glsl"
layout(set = 2, binding = 0) uniform sampler2D picture;

layout(location = 0) in vec2 in_point;
layout(location = 1) in vec3 in_position;
layout(location = 2) flat in vec4 in_colour;
layout(location = 3) flat in vec4 in_random;
layout(location = 4) flat in vec3 in_right;
layout(location = 5) flat in vec3 in_up;
layout(location = 6) in float in_shown;

layout(location = 0) out vec4 out_colour; // Already multiplied with its opacity.

float hash(vec2 p) {
    const uvec2 q = uvec2(ivec2(p)) * uvec2(1597334673u, 3812015801u);
    const uint n = (q.x ^ q.y) * 1597334673u;
    return float(n >> 8u) / 16777216.0;
}

float noise(vec2 p) {
    const vec2 cell = floor(p);
    const vec2 f = fract(p);
    const vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + vec2(1, 0)), u.x),
               mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), u.x), u.y);
}

float clumps(vec2 p) {
    return noise(p) * 0.55 + noise(p * 2.1 + 17.0) * 0.30 + noise(p * 4.3 + 41.0) * 0.15;
}

// The picture of a particle of this age. Fades from one part of the sheet to the next.
vec4 from_sheet(uvec2 sheet, float age) {
    const vec2 place = vec2(in_point.x, -in_point.y) * 0.5 + 0.5;
    const uint last = sheet.x * sheet.y - 1u;
    const float now = age * float(last + 1u);
    const uint first = min(uint(now), last);
    const uint second = min(first + 1u, last);
    // Not over the edge, where the next part begins.
    const vec2 half_point = 0.5 * vec2(sheet) / vec2(textureSize(picture, 0));
    const vec2 inside = sheet == uvec2(1u) ? place : clamp(place, half_point, 1.0 - half_point);
    const vec2 across = dFdx(place) / vec2(sheet);
    const vec2 down = dFdy(place) / vec2(sheet);
    const vec4 a = textureGrad(
        picture, (vec2(first % sheet.x, first / sheet.x) + inside) / vec2(sheet), across, down);
    const vec4 b = textureGrad(
        picture, (vec2(second % sheet.x, second / sheet.x) + inside) / vec2(sheet), across, down);
    return mix(a, b, fract(min(now, float(last))));
}

void main() {
    const Emitter e = emitters[constants.emitter_index];
    const View view = views[constants.view_index];
    const bool trail = constants.is_trail != 0u;
    const uint look = trail ? look_glow : e.look.x;
    const float away = length(in_point);
    if ((away >= 1.0 && look != look_picture) || in_colour.a <= 0.0) {
        discard;
    }
    const float rim = 1.0 - away;
    float cover;
    vec3 colour = in_colour.rgb;
    switch (look) {
    case look_smoke: {
        const float n = clumps(in_point * 1.6 + in_random.xy + in_random.z * 0.7);
        cover = smoothstep(0.10, 0.75, rim + (n - 0.5) * 0.9) * smoothstep(0.0, 0.25, rim);
        break;
    }
    case look_flame: {
        // Tongues that rise faster than the particle, and get narrow at the top.
        const vec2 p = vec2(in_point.x * (1.15 + 0.55 * in_point.y), in_point.y);
        const float n = clumps(vec2(p.x * 1.9, p.y * 1.3 - in_random.z * 2.2) + in_random.xy);
        const float body = 1.0 - length(p);
        cover = smoothstep(0.05, 0.60, body + (n - 0.55) * 1.1) * smoothstep(0.0, 0.2, rim);
        break;
    }
    case look_spark:
        cover = min(rim * rim * 2.2, 1.0);
        break;
    case look_drop:
        cover = smoothstep(0.0, 0.45, rim);
        break;
    case look_picture: {
        const vec4 texel = from_sheet(e.look.yz, in_random.z);
        cover = texel.a;
        colour *= texel.rgb;
        break;
    }
    default:
        cover = rim * rim;
        break;
    }
    // Large soft ones would show a hard line where they meet the ground.
    if (e.clock.w > 0.5 && look <= look_flame && !trail) {
        cover *= smoothstep(0.0, 0.30 * in_random.w, in_position.y - e.sprite.w);
    }
    const float opacity = cover * in_colour.a * in_shown;
    if (opacity < 0.002) {
        discard;
    }

    vec3 light = colour * (trail ? e.trail.z : e.sprite.x);
    if (look == look_smoke || look == look_drop) {
        // Lit as if it were a ball.
        const vec3 to_eye = cross(in_right, in_up);
        const vec3 normal = normalize(in_right * in_point.x + in_up * in_point.y +
                                      to_eye * sqrt(max(1.0 - away * away, 0.0)));
        vec3 arriving = view.sun_light.w > 0.5
                            ? sky_light(normalize(vec3(normal.x, abs(normal.y) + 0.4, normal.z)), 4.0)
                            : mix(view.ground.rgb, view.sky.rgb, normal.y * 0.5 + 0.5);
        for (uint i = 0; i < view.lights.y; ++i) {
            const Light source = lights[view.lights.x + i];
            const vec3 to_light = source.position.xyz - in_position * source.position.w;
            const float far = max(dot(to_light, to_light), 0.05);
            // Light also gets through, so the dark side is not black.
            const float facing = dot(normal, to_light / sqrt(far)) * 0.4 + 0.6;
            arriving += source.strength.rgb * facing * (source.position.w > 0.5 ? 1.0 / far : 0.55);
        }
        light += in_colour.rgb * arriving;
    }

    const vec3 from_eye = in_position - view.eye.xyz * view.eye.w;
    const float far = view.eye.w > 0.5 ? length(from_eye) : 0.0;
    const vec3 direction = view.eye.w > 0.5 ? from_eye / max(far, 1e-4) : -view.eye.xyz;
    const float clear = through_fog(view, view.eye.xyz * view.eye.w, direction, far);
    vec3 covering = light;
    if (view.fog.x > 0.0) {
        covering = mix(fog_light(view, direction), light, clear);
    }
    const float added = trail ? e.trail.w : e.sprite.y;
    const vec3 seen = mix(fit_to_screen(covering * view.sky.w),
                          fit_to_screen(light * view.sky.w) * clear, added);
    out_colour = vec4(max(seen, 0.0) * opacity, opacity * (1.0 - added));
}
