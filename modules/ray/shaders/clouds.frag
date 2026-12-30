// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#define ENVIRONMENT_SET 1
#include "environment.glsl"

// Walks along the ray through a layer of clouds. After Andrew Schneider, "The Real-Time
// Volumetric Cloudscapes of Horizon Zero Dawn", 2015. Lengths are in km.

layout(location = 0) in vec2 in_point;
layout(location = 0) out vec4 out_colour; // The light of the clouds, and what they let through.

const float planet = 6360.0;

// The distance to a height above the ground, looking up from below it. Written so that
// small differences between large numbers do not matter.
float distance_to_height(float from, float to, float up) {
    const float r = planet + from;
    const float b = r * up;
    const float c = (to - from) * (2.0 * planet + from + to);
    const float root = sqrt(max(b * b + c, 0.0));
    return b >= 0.0 ? c / (b + root) : root - b;
}

float between(float value, float low, float high) {
    return clamp((value - low) / (high - low), 0.0, 1.0);
}

// How dense the clouds are. `level` is the place in the layer, from 0 to 1.
float density_at(View view, vec3 place, float level, bool fine) {
    const vec3 moved = place + vec3(view.cloud_picture.x, 0.0, view.cloud_picture.y);
    // Fair weather clouds: flat below, round above, with gaps of blue.
    const float where = textureLod(cloud_noise, vec3(moved.xz / 23.0, 0.37).xzy, 0.0).g;
    const float coverage = clamp(view.clouds.x + (where - 0.55) * 0.75 * (1.0 - view.clouds.x), 0.0, 1.0);
    const float profile = smoothstep(0.0, 0.12, level) * (1.0 - smoothstep(0.30, 1.0, level));
    const vec4 shape = textureLod(cloud_noise, vec3(moved.x, moved.y * 1.2, moved.z) / 5.2, 0.0);
    const float lumps = shape.g * 0.625 + shape.b * 0.25 + shape.a * 0.125;
    const float base = between(shape.r, lumps - 1.0, 1.0) * profile;
    float density = between(base, 1.0 - coverage * 0.86, 1.0);
    if (density <= 0.0 || !fine) {
        return density;
    }
    // The edges are eaten away in small pieces: wispy below and billowy above.
    const vec3 small = textureLod(cloud_noise, moved / 0.83, 0.0).gba;
    const float detail = small.r * 0.55 + small.g * 0.30 + small.b * 0.15;
    const float bite = mix(detail, 1.0 - detail, clamp(level * 6.0, 0.0, 1.0)) * 0.32;
    return between(density, bite, 1.0);
}

float forward(float c, float g) {
    return (1.0 - g * g) / (4.0 * pi * pow(1.0 + g * g - 2.0 * g * c, 1.5));
}

void main() {
    const View view = views[constants.view_index];
    const vec3 direction = ray_through(view, in_point);
    const float bottom = view.clouds.z;
    const float thickness = view.clouds.w;
    const float top = bottom + thickness;
    const float height = max(view.eye.y * view.eye.w * 0.001, 0.0);
    out_colour = vec4(0.0, 0.0, 0.0, 1.0);

    // Where the ray enters and leaves the layer.
    float start = 0.0;
    float end = 0.0;
    if (height < bottom) {
        if (direction.y < 0.005) {
            return;
        }
        start = distance_to_height(height, bottom, direction.y);
        end = distance_to_height(height, top, direction.y);
    } else if (height > top) {
        if (direction.y > -0.005) {
            return;
        }
        start = (height - top) / -direction.y;
        end = (height - bottom) / -direction.y;
    } else {
        end = direction.y > 0.0 ? distance_to_height(height, top, direction.y)
                                : (height - bottom) / max(-direction.y, 0.002);
    }
    const float farthest = 60.0;
    if (start > farthest) {
        return;
    }
    end = min(end, start + 14.0);

    // The brighter one of sun and moon lights the clouds.
    const bool day = dot(view.sun_colour.rgb, vec3(1.0)) >= dot(view.moon_colour.rgb, vec3(1.0));
    const vec3 to_light = day ? view.sun_direction.xyz : view.moon_direction.xyz;
    const vec3 light_colour = (day ? view.sun_colour.rgb : view.moon_colour.rgb) * pi;
    const float c = dot(direction, to_light);
    const float phase = mix(forward(c, -0.15), forward(c, 0.75), 0.42);
    const vec3 above = sky_light(vec3(0.0, 1.0, 0.0), 5.0);
    const vec3 around = sky_light(normalize(vec3(direction.x, 0.25, direction.z)), 5.0);

    const float strength = view.clouds.y * 34.0; // Lost light per km, at full density.
    const int steps = int(mix(76.0, 44.0, clamp(abs(direction.y) * 1.6, 0.0, 1.0)));
    const float size = (end - start) / float(steps);
    float t = start + size * scatter_noise(gl_FragCoord.xy);
    vec3 light = vec3(0.0);
    float through = 1.0;
    float weighted = 0.0;
    float weights = 0.0;
    for (int i = 0; i < steps && through > 0.015; ++i, t += size) {
        // The layer is bent like the planet.
        const vec2 along = direction.xz * t;
        const float altitude = height + direction.y * t + dot(along, along) / (2.0 * planet);
        const float level = (altitude - bottom) / thickness;
        if (level <= 0.0 || level >= 1.0) {
            continue;
        }
        const vec3 place = vec3(view.eye.x * 0.001 + along.x, altitude, view.eye.z * 0.001 + along.y);
        const float density = density_at(view, place, level, true);
        if (density <= 0.0) {
            continue;
        }
        // How much cloud is between here and the light.
        float shade = 0.0;
        float reach = 0.05;
        float walked = 0.0;
        for (int k = 0; k < 5; ++k) {
            const float middle = walked + reach * 0.5;
            const vec3 q = place + to_light * middle;
            const float other = (q.y - bottom) / thickness;
            if (other > 0.0 && other < 1.0) {
                shade += density_at(view, q, other, false) * reach;
            }
            walked += reach;
            reach *= 1.9;
        }
        const float lost = density * strength;
        // Light that bounces around in the cloud gets farther than the straight kind.
        const float straight = exp(-shade * strength);
        const float bounced = exp(-shade * strength * 0.18);
        // And after many bounces a little gets through even an overcast sky, without colour.
        const float deep = exp(-shade * strength * 0.02);
        const vec3 direct = light_colour * (phase * straight + 0.17 * bounced + 0.05 * deep);
        const vec3 ambient = mix(around * 0.45, above * 1.3 + around * 0.2, level) * mix(0.6, 1.0, level);
        const vec3 grey = mix(ambient, vec3(dot(ambient, vec3(0.3, 0.5, 0.2))), 0.6);
        const float kept = exp(-lost * size);
        light += through * (direct + grey) * (1.0 - kept);
        weighted += t * through * (1.0 - kept);
        weights += through * (1.0 - kept);
        through *= kept;
    }
    if (weights <= 0.0) {
        return;
    }
    // Far clouds fade into the air.
    const float away = weighted / weights;
    const float haze = exp(-max(away - 1.0, 0.0) / 17.0) *
                       (1.0 - smoothstep(farthest * 0.55, farthest * 0.95, away));
    out_colour = vec4(light * haze, 1.0 - (1.0 - through) * haze);
}
