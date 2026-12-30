// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#define ENVIRONMENT_SET 1
#include "environment.glsl"

// Paints the light of the air in every direction, without sun, moon and clouds. Air
// scatters blue light more than red, which is all there is to blue skies and red sunsets.
// The numbers are those of Sebastien Hillaire, "A Scalable and Production Ready Sky and
// Atmosphere Rendering Technique", 2020. Must match atmosphere.cpp. Lengths are in km.

layout(location = 0) in vec2 in_point;
layout(location = 0) out vec4 out_colour;

const float planet = 6360.0;
const float air_top = 6460.0;
const vec3 rayleigh = vec3(5.802e-3, 13.558e-3, 33.1e-3);
const float mie = 3.996e-3;
const float mie_all = 8.396e-3; // Scattered and swallowed.
const vec3 ozone = vec3(0.650e-3, 1.881e-3, 0.085e-3);

// How much air of each kind is at a height.
vec3 air_at(float height) {
    return vec3(exp(-height / 8.0), exp(-height / 1.2), max(1.0 - abs(height - 25.0) / 15.0, 0.0));
}

vec3 extinction(vec3 air) {
    return rayleigh * air.x + mie_all * air.y + ozone * air.z;
}

// The distance to a sphere around the centre of the planet, from inside.
float distance_to(float radius, float r, float mu) {
    return -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + radius * radius, 0.0));
}

bool hits_ground(float r, float mu) {
    return mu < 0.0 && r * r * (mu * mu - 1.0) + planet * planet > 0.0;
}

// How much light arrives from outside of the air.
vec3 arriving(float r, float mu) {
    if (hits_ground(r, mu)) {
        return vec3(0.0);
    }
    const int steps = 10;
    const float whole = distance_to(air_top, r, mu);
    vec3 depth = vec3(0.0);
    float last = 0.0;
    for (int i = 1; i <= steps; ++i) {
        const float part = float(i) / float(steps);
        const float t = whole * part * part; // Closer steps where the air is thicker.
        const float middle = 0.5 * (t + last);
        const float height = sqrt(r * r + middle * middle + 2.0 * r * mu * middle) - planet;
        depth += extinction(air_at(max(height, 0.0))) * (t - last);
        last = t;
    }
    return exp(-depth);
}

float rayleigh_phase(float c) { return 3.0 / (16.0 * pi) * (1.0 + c * c); }

float mie_phase(float c) {
    const float g = 0.8;
    const float k = 3.0 / (8.0 * pi) * (1.0 - g * g) / (2.0 + g * g);
    return k * (1.0 + c * c) / pow(1.0 + g * g - 2.0 * g * c, 1.5);
}

void main() {
    const View view = views[constants.view_index];
    const vec3 direction = sky_direction(in_point * 0.5 + 0.5);
    const float height = clamp(view.eye.y * view.eye.w * 0.001, 0.05, 50.0);
    const float r = planet + height;
    const float mu = direction.y;
    const bool ground = hits_ground(r, mu);
    const float whole = ground
        ? -r * mu - sqrt(max(r * r * (mu * mu - 1.0) + planet * planet, 0.0))
        : distance_to(air_top, r, mu);

    // Light at strength 1 is what makes a white surface white, which is pi times brighter
    // than the light that such a surface gives off.
    const vec3 to_light[2] = vec3[](view.sun_direction.xyz, view.moon_direction.xyz);
    const vec3 strength[2] = vec3[](view.sun_light.rgb * pi, view.moon_light.rgb * pi);
    float rayleigh_part[2];
    float mie_part[2];
    for (int i = 0; i < 2; ++i) {
        const float c = dot(direction, to_light[i]);
        rayleigh_part[i] = rayleigh_phase(c);
        mie_part[i] = mie_phase(c);
    }

    const int steps = 28;
    vec3 light = vec3(0.0);
    vec3 through = vec3(1.0);
    float last = 0.0;
    for (int i = 1; i <= steps; ++i) {
        const float part = float(i) / float(steps);
        const float t = whole * part * part;
        const float size = t - last;
        const float middle = 0.5 * (t + last);
        last = t;
        const vec3 place = vec3(0.0, r, 0.0) + direction * middle;
        const float distance_out = length(place);
        const vec3 up = place / distance_out;
        const vec3 air = air_at(max(distance_out - planet, 0.0));
        const vec3 lost = extinction(air);
        vec3 scattered = vec3(0.0);
        for (int k = 0; k < 2; ++k) {
            if (dot(strength[k], vec3(1.0)) <= 0.0) {
                continue;
            }
            const float c = dot(up, to_light[k]);
            const vec3 here = strength[k] * arriving(distance_out, c);
            scattered += here * (rayleigh * air.x * rayleigh_part[k] + mie * air.y * mie_part[k]);
            // Light that was scattered before comes from everywhere, also a while after
            // the sun has set. A rough estimate of it.
            const vec3 again = strength[k] * vec3(0.86, 0.84, 1.20) *
                               exp(-extinction(vec3(1.0, 1.0, 0.0)) * 12.0) *
                               smoothstep(-0.18, 0.25, c);
            scattered += again * (rayleigh * air.x + mie * air.y) * (0.8 / (4.0 * pi));
        }
        const vec3 kept = exp(-lost * size);
        // What this piece adds, with its own shade in itself.
        light += through * scattered * (1.0 - kept) / max(lost, vec3(1e-7));
        through *= kept;
    }
    if (ground) {
        // A plain country, far away.
        vec3 reached = vec3(0.0);
        for (int k = 0; k < 2; ++k) {
            reached += strength[k] / pi * arriving(planet + 0.01, to_light[k].y) *
                       max(to_light[k].y, 0.0);
        }
        light += through * reached * vec3(0.17, 0.18, 0.17);
    }
    const vec3 night = vec3(0.0010, 0.0014, 0.0026) * view.fog.z;
    out_colour = vec4(light * view.moon_light.w + night, 1.0);
}
