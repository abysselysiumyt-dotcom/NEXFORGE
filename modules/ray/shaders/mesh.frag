// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout(set = 1, binding = 0) uniform sampler2D colour_map;
layout(set = 1, binding = 1) uniform sampler2D metallic_roughness_map;
layout(set = 1, binding = 2) uniform sampler2D normal_map;
layout(set = 1, binding = 3) uniform sampler2D occlusion_map;
layout(set = 1, binding = 4) uniform sampler2D emission_map;

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec3 in_colour;
layout(location = 3) in vec2 in_uv;
layout(location = 4) flat in uint in_object;

layout(location = 0) out vec4 out_colour;

const float pi = 3.14159265;

// The normal with the detail of the normal map. The directions of the texture on the
// surface come from how position and coordinates change from pixel to pixel, so meshes
// need no tangents.
vec3 detailed_normal(vec3 normal, vec3 texel, float strength, vec3 dx, vec3 dy, vec2 uv_dx,
                     vec2 uv_dy) {
    const float determinant = uv_dx.x * uv_dy.y - uv_dy.x * uv_dx.y;
    if (strength == 0.0 || abs(determinant) < 1e-20) {
        return normal;
    }
    vec3 tangent = (dx * uv_dy.y - dy * uv_dx.y) * sign(determinant);
    // Coordinates go down in a picture, but the map's Y goes up.
    vec3 up = (dx * uv_dy.x - dy * uv_dx.x) * sign(determinant);
    tangent -= normal * dot(normal, tangent);
    up -= normal * dot(normal, up);
    if (dot(tangent, tangent) < 1e-30 || dot(up, up) < 1e-30) {
        return normal;
    }
    vec3 detail = texel * 2.0 - 1.0;
    detail.xy *= strength;
    return normalize(normalize(tangent) * detail.x + normalize(up) * detail.y + normal * detail.z);
}

// Light from the direction, as a rough surface sees it: blurred between sky and ground.
vec3 surroundings(View view, vec3 direction, float roughness) {
    const float blur = max(roughness, 0.05);
    return mix(view.ground.rgb, view.sky.rgb, clamp(0.5 + 0.5 * direction.y / blur, 0.0, 1.0));
}

// How much of the surroundings a surface mirrors: a factor for f0, and what is added.
// From Brian Karis, "Physically Based Shading on Mobile", 2014.
vec2 mirrored_part(float roughness, float n_dot_v) {
    const vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    const float a = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    return vec2(-1.04, 1.04) * a + r.zw;
}

// GGX with Smith's height-correlated masking, times pi because of how Light::strength is
// defined.
float highlight(float roughness, float n_dot_v, float n_dot_l, float n_dot_h) {
    const float a = roughness * roughness;
    const float a2 = a * a;
    const float d = (n_dot_h * a2 - n_dot_h) * n_dot_h + 1.0;
    const float masking = n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0 - a2) + a2) +
                          n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0 - a2) + a2);
    return a2 / (d * d) * 0.5 / max(masking, 1e-5);
}

// Fits bright light into what a screen can show. Leaves colours below 0.76 nearly as they
// are. This is the "Khronos PBR Neutral" tone mapper.
vec3 fit_to_screen(vec3 colour) {
    const float start = 0.8 - 0.04;
    const float desaturation = 0.15;
    const float low = min(colour.r, min(colour.g, colour.b));
    colour -= low < 0.08 ? low - 6.25 * low * low : 0.04;
    const float peak = max(colour.r, max(colour.g, colour.b));
    if (peak < start) {
        return colour;
    }
    const float d = 1.0 - start;
    const float new_peak = 1.0 - d * d / (peak + d - start);
    colour *= new_peak / peak;
    const float g = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0);
    return mix(colour, vec3(new_peak), g);
}

void main() {
    const Object object = objects[in_object];
    const View view = views[constants.view_index];

    // Everything that compares neighbouring pixels has to come before any branch.
    const vec3 dx = dFdx(in_position);
    const vec3 dy = dFdy(in_position);
    const vec2 uv_dx = dFdx(in_uv);
    const vec2 uv_dy = dFdy(in_uv);
    const vec4 colour_texel = texture(colour_map, in_uv);
    const vec4 metallic_roughness = texture(metallic_roughness_map, in_uv);
    const vec3 normal_texel = texture(normal_map, in_uv).xyz;
    const float occlusion_texel = texture(occlusion_map, in_uv).r;
    const vec3 emission = object.emission.rgb * texture(emission_map, in_uv).rgb;

    if (colour_texel.a < object.colour.w) {
        discard;
    }
    const vec3 colour = in_colour * colour_texel.rgb;
    if (object.normal_columns[0].w < 0.5) {
        out_colour = vec4(colour, 1.0);
        return;
    }

    const float metallic = clamp(object.surface.x * metallic_roughness.b, 0.0, 1.0);
    // A perfect mirror would only show point lights by chance.
    const float roughness = clamp(object.surface.y * metallic_roughness.g, 0.045, 1.0);
    const float occlusion = 1.0 + object.surface.w * (occlusion_texel - 1.0);
    const vec3 diffuse = colour * (1.0 - metallic);
    const vec3 f0 = mix(vec3(0.04), colour, metallic);

    const vec3 smooth_normal = normalize(gl_FrontFacing ? in_normal : -in_normal);
    const vec3 n = detailed_normal(smooth_normal, normal_texel, object.surface.z, dx, dy, uv_dx, uv_dy);
    const vec3 v = normalize(view.eye.xyz - in_position * view.eye.w);
    const float n_dot_v = max(dot(n, v), 1e-3);

    // Light from all around. Includes light that bounces several times within a rough
    // surface, so that nothing is lost. After Fdez-Aguera, "A Multiple-Scattering
    // Microfacet Model for Real-Time Image-based Lighting", 2019.
    const vec2 part = mirrored_part(roughness, n_dot_v);
    const vec3 once = f0 * part.x + part.y;
    const float missing = 1.0 - (part.x + part.y);
    const vec3 average = f0 + (1.0 - f0) / 21.0;
    const vec3 again = missing * once * average / (1.0 - average * missing);
    vec3 light = once * surroundings(view, reflect(-v, n), roughness) +
                 (again + diffuse * (1.0 - once - again)) * surroundings(view, n, 1.0);
    light *= occlusion;

    for (uint i = 0; i < view.lights.y; ++i) {
        const Light source = lights[view.lights.x + i];
        const vec3 to_light = source.position.xyz - in_position * source.position.w;
        const float distance_squared = max(dot(to_light, to_light), 1e-4);
        const vec3 l = to_light / sqrt(distance_squared);
        // Neither the smooth nor the detailed surface may face away.
        const float n_dot_l = dot(n, l);
        if (n_dot_l <= 0.0 || dot(smooth_normal, l) <= 0.0) {
            continue;
        }
        const vec3 h = normalize(v + l);
        const float edge = pow(1.0 - clamp(dot(v, h), 0.0, 1.0), 5.0);
        const vec3 fresnel = f0 + (1.0 - f0) * edge;
        const float n_dot_h = clamp(dot(n, h), 0.0, 1.0);
        const vec3 reflected =
            diffuse * (1.0 - fresnel) + fresnel * highlight(roughness, n_dot_v, n_dot_l, n_dot_h);
        const float falloff = source.position.w > 0.5 ? 1.0 / distance_squared : 1.0;
        light += reflected * source.strength.rgb * (falloff * n_dot_l);
    }

    // Linear light. The sRGB render target encodes it for display.
    out_colour = vec4(fit_to_screen((light + emission) * view.sky.w), 1.0);
}
