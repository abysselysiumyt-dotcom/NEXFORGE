// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

// Only for surfaces with holes, such as leaves.
layout(set = 1, binding = 0) uniform sampler2D colour_map;

layout(location = 0) in vec2 in_uv;
layout(location = 1) flat in uint in_object;

void main() {
    if (texture(colour_map, in_uv).a < objects[in_object].colour.w) {
        discard;
    }
}
