// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout(location = 0) in vec3 in_position;
layout(location = 3) in vec2 in_uv;

layout(location = 0) out vec2 out_uv;
layout(location = 1) flat out uint out_object;

void main() {
    const uint number = numbers[gl_InstanceIndex];
    const vec4 world = objects[number].world_from_object * vec4(in_position, 1.0);
    gl_Position = views[constants.view_index].shadow_from_world[constants.cascade] * world;
    out_uv = in_uv;
    out_object = number;
}
