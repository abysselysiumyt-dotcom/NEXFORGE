// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "water.glsl"
#include "water_light.glsl"

// What one sees with the camera in the water. Its surface is drawn over this.
layout(location = 0) in vec2 in_point;
layout(location = 0) out vec4 out_colour;

void main() {
    const View view = views[constants.view_index];
    const Water water = waters[constants.water_index];
    const vec3 eye = view.eye.xyz;
    const vec3 direction = ray_through(view, in_point);
    in_position = eye;
    vec2 place = in_point * 0.5 + 0.5;
    // Everything sways a little.
    const float t = view.ground.w;
    place += vec2(sin(t * 1.1 + place.y * 17.0), cos(t * 0.9 + place.x * 15.0)) * 0.0012;
    const float solid = distance_to_solid(view, place, eye, direction);
    const float end = way_through(water, eye, direction);
    const float way = min(solid, end);
    const Daylight day = daylight(view, eye);
    vec3 under = picture_behind(view, place, 0.0);
    if (solid < end) {
        const vec3 there = eye + direction * solid;
        under *= light_net(view, water, there, day.to_sun);
        under *= left_after(water, max(water.centre.y - there.y, 0.0) * 0.4);
    }
    const vec3 left = left_after(water, way);
    // Darker below, brighter above and towards the sun.
    const float up = 1.1 + 0.6 * direction.y;
    const float towards = pow(max(dot(direction, day.to_sun), 0.0), 6.0);
    const vec3 glow = deep_light(water, day) * (up + towards);
    out_colour = vec4(under * left + shown(view, glow * (1.0 - left)), 1.0);
}
