// SPDX-License-Identifier: Apache-2.0
#version 460

// The first triangle has no vertex buffer: positions come from the vertex index.
// Vulkan clip space has +Y pointing down, so the first vertex is the top one.
const vec2 positions[3] = vec2[](vec2(0.0, -0.6), vec2(0.6, 0.6), vec2(-0.6, 0.6));
const vec3 colours[3] = vec3[](vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0));

layout(location = 0) out vec3 out_colour;

void main() {
    gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
    out_colour = colours[gl_VertexIndex];
}
