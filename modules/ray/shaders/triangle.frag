// SPDX-License-Identifier: Apache-2.0
#version 460

layout(location = 0) in vec3 in_colour;
layout(location = 0) out vec4 out_colour;

void main() {
    // Linear light. The sRGB render target encodes it for display.
    out_colour = vec4(in_colour, 1.0);
}
