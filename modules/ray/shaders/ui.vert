// SPDX-License-Identifier: Apache-2.0
#version 460

layout(push_constant) uniform Constants {
    vec2 clip_from_pixels;
} constants;

layout(location = 0) in vec2 in_position; // Pixels from the top left.
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_colour; // sRGB, as interface colours are usually given.

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_colour;

vec3 linear_from_srgb(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
}

void main() {
    gl_Position = vec4(in_position * constants.clip_from_pixels - 1.0, 0.0, 1.0);
    out_uv = in_uv;
    out_colour = vec4(linear_from_srgb(in_colour.rgb), in_colour.a);
}
