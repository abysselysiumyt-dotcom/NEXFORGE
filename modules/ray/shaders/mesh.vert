// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec3 in_colour;
layout(location = 3) in vec2 in_uv;

layout(location = 0) centroid out vec3 out_position;
layout(location = 1) centroid out vec3 out_normal;
layout(location = 2) centroid out vec3 out_colour;
layout(location = 3) centroid out vec2 out_uv;
layout(location = 4) flat out uint out_object;

void main() {
    // Each object is drawn as one instance, whose number is its place in the list.
    const Object object = objects[gl_InstanceIndex];
    const vec4 world = object.world_from_object * vec4(in_position, 1.0);
    gl_Position = views[constants.view_index].clip_from_world * world;
    const mat3 normals = mat3(
        object.normal_columns[0].xyz, object.normal_columns[1].xyz, object.normal_columns[2].xyz);
    out_position = world.xyz;
    out_normal = normals * in_normal;
    out_colour = in_colour * object.colour.rgb;
    out_uv = in_uv;
    out_object = gl_InstanceIndex;
}
