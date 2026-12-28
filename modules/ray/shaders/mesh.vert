// SPDX-License-Identifier: Apache-2.0
#version 460

// Must match ObjectConstants in mesh_pass.cpp.
layout(push_constant) uniform Object {
    mat4 clip_from_object;
    vec4 normal_columns[3]; // The first w is 1 for lit objects, 0 for unlit ones.
    vec4 colour;
} object;

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec3 in_colour;

layout(location = 0) out vec3 out_normal;
layout(location = 1) out vec3 out_colour;

void main() {
    gl_Position = object.clip_from_object * vec4(in_position, 1.0);
    const mat3 world_from_object = mat3(
        object.normal_columns[0].xyz, object.normal_columns[1].xyz, object.normal_columns[2].xyz);
    out_normal = world_from_object * in_normal;
    out_colour = in_colour * object.colour.rgb;
}
