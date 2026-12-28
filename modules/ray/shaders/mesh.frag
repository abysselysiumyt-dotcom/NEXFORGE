// SPDX-License-Identifier: Apache-2.0
#version 460

// Must match ObjectConstants in mesh_pass.cpp.
layout(push_constant) uniform Object {
    mat4 clip_from_object;
    vec4 normal_columns[3]; // The first w is 1 for lit objects, 0 for unlit ones.
    vec4 colour;
} object;

layout(location = 0) in vec3 in_normal;
layout(location = 1) in vec3 in_colour;

layout(location = 0) out vec4 out_colour;

// Fixed preview light, only there to make shapes readable. It is not physically
// based and will be replaced when materials and light sources are added.
const vec3 to_light = vec3(0.40, 0.80, 0.45);

void main() {
    vec3 light = vec3(1.0);
    if (object.normal_columns[0].w > 0.5) {
        const vec3 normal = normalize(in_normal);
        const float direct = max(dot(normal, normalize(to_light)), 0.0);
        const float sky = 0.5 + 0.5 * normal.y;
        light = vec3(0.80 * direct + mix(0.04, 0.16, sky));
    }
    // Linear light. The sRGB render target encodes it for display.
    out_colour = vec4(in_colour * light, 1.0);
}
