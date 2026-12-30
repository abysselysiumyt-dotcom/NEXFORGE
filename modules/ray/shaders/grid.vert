// SPDX-License-Identifier: Apache-2.0
#version 460

layout(push_constant) uniform Constants {
    mat4 view_projection;
    vec4 eye; // w is how far the grid reaches.
    float line_width; // In pixels.
} constants;

layout(location = 0) out vec3 out_position;

void main() {
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
                                   vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    const vec2 centre = constants.eye.xz;
    const vec2 ground = centre + corners[gl_VertexIndex] * constants.eye.w;
    out_position = vec3(ground.x, 0.0, ground.y);
    gl_Position = constants.view_projection * vec4(out_position, 1.0);
    // A little nearer than it is, so that it wins against a floor at the same height.
    gl_Position.z *= 1.0005;
}
