// SPDX-License-Identifier: Apache-2.0
#version 460

// One triangle that covers the whole picture, infinitely far away.
layout(location = 0) out vec2 out_point; // From -1 to 1.

void main() {
    out_point = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0);
    gl_Position = vec4(out_point, 0.0, 1.0);
}
