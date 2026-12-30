// SPDX-License-Identifier: Apache-2.0
#version 460

layout(push_constant) uniform Constants {
    mat4 view_projection;
    vec4 eye; // w is how far the grid reaches.
    float line_width; // In pixels.
} constants;

layout(location = 0) in vec3 in_position;
layout(location = 0) out vec4 out_colour;

// How much of this pixel a line of about one pixel width covers.
float line(float distance_to_line, float pixel) {
    return clamp(1.2 - distance_to_line / max(pixel, 1e-6), 0.0, 1.0);
}

float grid(vec2 p, vec2 pixel, float size) {
    const vec2 distance_to_line = abs(fract(p / size + 0.5) - 0.5) * size;
    const float covered = max(line(distance_to_line.x, pixel.x), line(distance_to_line.y, pixel.y));
    // Fade out before the lines are so close that they flicker.
    return covered * clamp(1.0 - max(pixel.x, pixel.y) * 4.0 / size, 0.0, 1.0);
}

void main() {
    const vec2 p = in_position.xz;
    const vec2 pixel = fwidth(p) * constants.line_width;
    const float fine = grid(p, pixel, 1.0) * 0.22;
    const float coarse = grid(p, pixel, 10.0) * 0.40;
    vec4 colour = vec4(vec3(0.75), max(fine, coarse));
    // The grid lines that lie under the axes would show as a pale fringe.
    colour.a *= 1.0 - max(line(abs(p.y), pixel.y * 3.0), line(abs(p.x), pixel.x * 3.0));
    const float x_axis = line(abs(p.y), pixel.y * 1.5);
    const float z_axis = line(abs(p.x), pixel.x * 1.5);
    colour = mix(colour, vec4(0.80, 0.08, 0.08, 0.9), x_axis);
    colour = mix(colour, vec4(0.08, 0.20, 0.85, 0.9), z_axis);
    const float away = length(p - constants.eye.xz) / constants.eye.w;
    colour.a *= clamp(1.0 - away, 0.0, 1.0);
    out_colour = colour;
}
