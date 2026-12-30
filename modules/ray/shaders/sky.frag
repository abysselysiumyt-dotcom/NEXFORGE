// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#define ENVIRONMENT_SET 1
#include "environment.glsl"

// What is behind all objects: air, stars, sun, moon, clouds, and the fog before them.

layout(location = 0) in vec2 in_point;
layout(location = 0) out vec4 out_colour;

float hash(vec3 p) {
    p = fract(p * 0.3183099 + vec3(0.71, 0.113, 0.419));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float smooth_noise(vec3 p) {
    const vec3 cell = floor(p);
    const vec3 f = fract(p);
    const vec3 u = f * f * (3.0 - 2.0 * f);
    float sum = 0.0;
    for (int i = 0; i < 8; ++i) {
        const vec3 corner = vec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        const vec3 part = mix(1.0 - u, u, corner);
        sum += hash(cell + corner) * part.x * part.y * part.z;
    }
    return sum;
}

vec3 stars(vec3 direction) {
    const vec3 p = direction * 210.0;
    const vec3 cell = floor(p);
    const float luck = hash(cell);
    if (luck < 0.988) {
        return vec3(0.0);
    }
    const vec3 place = cell + 0.3 + 0.4 * vec3(hash(cell + 3.1), hash(cell + 5.7), hash(cell + 9.2));
    // Never smaller than a pixel, or else stars would flicker.
    const float size = max(0.10, length(fwidth(direction)) * 210.0 * 0.55);
    const float d = length(p - place) / size;
    const float bright = pow((luck - 0.988) / 0.012, 6.0) * 3.0 + 0.25;
    const vec3 tint = mix(vec3(1.0, 0.82, 0.66), vec3(0.72, 0.83, 1.0), hash(cell + 1.7));
    return tint * bright * exp(-d * d * 1.5);
}

// The moon as a ball in the light of the sun, with dark seas and craters.
vec4 moon(View view, vec3 direction, float edge) {
    const float radius = 0.021; // About five times its real size, which looks natural.
    const vec3 to = view.moon_direction.xyz;
    const vec3 side = normalize(cross(abs(to.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0), to));
    const vec3 up = cross(to, side);
    const vec2 p = vec2(dot(direction, side), dot(direction, up)) / radius;
    const float d = length(p);
    if (dot(direction, to) < 0.0 || d > 1.0 + edge / radius) {
        return vec4(0.0);
    }
    const vec3 n = vec3(p, sqrt(max(1.0 - d * d, 0.0)));
    const float seas = smoothstep(0.42, 0.62, smooth_noise(n * 2.3 + 4.0) * 0.65 +
                                                  smooth_noise(n * 5.1 + 9.0) * 0.35);
    const float craters = smooth_noise(n * 13.0) * 0.6 + smooth_noise(n * 27.0) * 0.4;
    vec3 colour = mix(vec3(0.95, 0.94, 0.90), vec3(0.52, 0.53, 0.55), seas);
    colour *= 0.78 + 0.38 * craters;
    colour *= 0.55 + 0.45 * sqrt(n.z); // Darker at its rim, a little.
    return vec4(colour, 1.0 - smoothstep(1.0 - edge / radius, 1.0 + edge / radius, d));
}

void main() {
    const View view = views[constants.view_index];
    const vec3 direction = ray_through(view, in_point);
    const float pixel = max(length(fwidth(direction)), 1e-5);
    vec3 light = view.background.rgb;
    if (view.sun_light.w > 0.5) {
        light = sky_light(direction, 0.0);
        // Neither shines through the ground.
        const float over_ground = smoothstep(-pixel, pixel, direction.y);
        const float dark = view.fog.z;
        if (dark > 0.0 && direction.y > 0.0) {
            light += stars(direction) * view.sun_colour.w * dark * smoothstep(0.0, 0.25, direction.y);
        }
        if (view.moon_direction.w > 0.5) {
            const vec4 disc = moon(view, direction, pixel);
            const float strength = max(view.moon_light.r, max(view.moon_light.g, view.moon_light.b));
            const vec3 tint = view.moon_light.rgb / max(strength, 1e-4);
            // By day it is pale, since the air before it is bright.
            const vec3 shine = disc.rgb * tint * mix(0.22, 1.05, dark);
            light = mix(light, light * (1.0 - 0.9 * dark) + shine, disc.a * over_ground);
            const float near = max(dot(direction, view.moon_direction.xyz), 0.0);
            light += view.moon_colour.rgb * over_ground *
                     (0.9 * pow(near, 900.0) + 0.16 * pow(near, 60.0)) * dark;
        }
        if (view.sun_direction.w > 0.5) {
            // Twice its real size. The glow is what eyes and lenses add.
            const float away = acos(clamp(dot(direction, view.sun_direction.xyz), -1.0, 1.0));
            const float disc = 1.0 - smoothstep(0.0095 - pixel, 0.0095 + pixel, away);
            const float glow = 0.55 * exp(-away * 38.0) + 0.10 * exp(-away * 8.0);
            light += view.sun_colour.rgb * (disc * 26.0 + glow) * over_ground;
        }
    }
    if (view.clouds.y > 0.0) {
        const vec2 place = (in_point * 0.5 + 0.5) * view.cloud_picture.zw;
        const vec2 half_texel = 0.5 / vec2(textureSize(cloud_picture, 0));
        // Only a part of the image is painted. Beyond it can be anything, so stay clear of it by
        // more than the GPU's error in blending.
        const vec2 low = half_texel * 1.2;
        const vec2 high = view.cloud_picture.zw - low;
        // Each pixel of the clouds began at another distance, so their neighbours together
        // are smoother.
        vec4 clouds = vec4(0.0);
        for (int i = 0; i < 9; ++i) {
            const vec2 offset = vec2(i % 3 - 1, i / 3 - 1);
            const float weight = (2.0 - abs(offset.x)) * (2.0 - abs(offset.y)) / 16.0;
            clouds += weight * textureLod(cloud_picture,
                                          clamp(place + offset * 2.6 * half_texel, low, high), 0.0);
        }
        light = light * clouds.a + clouds.rgb;
    }
    const float clear = through_fog(view, view.eye.xyz * view.eye.w, direction, 40000.0);
    light = mix(fog_light(view, direction), light, clear);
    vec3 colour = fit_to_screen(light * view.sky.w);
    // Less than one step of brightness, so that wide gradients show no bands.
    colour += (scatter_noise(gl_FragCoord.xy) - 0.5) / 255.0 * max(sqrt(max(colour, 0.0)), 0.06);
    out_colour = vec4(max(colour, 0.0), 1.0);
}
