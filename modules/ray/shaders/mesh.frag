// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#define ENVIRONMENT_SET 2
#include "environment.glsl"
#include "mesh_inputs.glsl"
#include "surface.glsl"
#include "lighting.glsl"

layout(set = 1, binding = 0) uniform sampler2D colour_map;
layout(set = 1, binding = 1) uniform sampler2D metallic_roughness_map;
layout(set = 1, binding = 2) uniform sampler2D normal_map;
layout(set = 1, binding = 3) uniform sampler2D occlusion_map;
layout(set = 1, binding = 4) uniform sampler2D emission_map;

layout(location = 0) out vec4 out_colour;

void main() {
    const Object object = objects[in_object];

    // Everything that compares neighbouring pixels has to come before any branch.
    const Changes d = changes();
    const vec4 colour_texel = texture(colour_map, in_uv);
    const vec4 metallic_roughness = texture(metallic_roughness_map, in_uv);
    const vec3 normal_texel = texture(normal_map, in_uv).xyz;
    const float occlusion_texel = texture(occlusion_map, in_uv).r;

    Surface surface = plain_surface();
    surface.colour = in_colour * colour_texel.rgb;
    surface.metallic = object.surface.x * metallic_roughness.b;
    surface.roughness = object.surface.y * metallic_roughness.g;
    surface.emission = object.emission.rgb * texture(emission_map, in_uv).rgb;
    surface.normal = normal_texel * 2.0 - 1.0;
    surface.normal.xy *= object.surface.z;
    surface.occlusion = 1.0 + object.surface.w * (occlusion_texel - 1.0);
    surface.opacity = colour_texel.a;

    if (surface.opacity < object.colour.w) {
        discard;
    }
    if (object.normal_columns[0].w < 0.5) {
        out_colour = vec4(surface.colour, 1.0);
        return;
    }
    const View view = views[constants.view_index];
    // Linear light. The sRGB render target encodes it for display.
    out_colour = vec4(fit_to_screen(add_fog(view, lit(view, surface, d)) * view.sky.w), 1.0);
}
