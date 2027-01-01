// The frame around a material that was made from nodes. shader_compiler.cpp puts the code of the
// material where MATERIAL_CODE is included. That defines
//     void material(inout Surface surface)
//     vec3 material_offset()
// and, if it is not an ordinary one, SHADING_MODEL, BLEND_MODE and some of these:
//     ANISOTROPY, WORLD_NORMALS, NO_FOG, DITHER_MASK, DEPTH_OFFSET, BEHIND (see below)
// Defines MATERIAL_SHADOW for the version that only leaves holes in shadows.
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#include "mesh_inputs.glsl"
#include "surface.glsl"

#define position_here in_position
#define normal_here normalize(gl_FrontFacing ? in_normal : -in_normal)
#define colour_here in_colour
#define uv_here in_uv
#define object_here in_object
#define texture_biased(picture, place, bias) texture(picture, place, bias)
#include "material_inputs.glsl"
#include "MATERIAL_CODE"

Surface calculated() {
    Surface surface = plain_surface();
    material(surface);
    return surface;
}

bool is_hole(Surface surface) {
#ifdef DITHER_MASK
    // After Jimenez, "Next Generation Post Processing in Call of Duty", 2014.
    const float limit =
        fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    return surface.mask <= limit;
#else
    return surface.mask < objects[in_object].colour.w;
#endif
}

#ifdef MATERIAL_SHADOW
void main() {
    if (is_hole(calculated())) {
        discard;
    }
}
#else
#define ENVIRONMENT_SET 2
#include "environment.glsl"
#include "lighting.glsl"
layout(location = 0) out vec4 out_colour;

#ifdef BEHIND
#define BEHIND_STRAIGHT 1 // Only tints it.
#define BEHIND_INDEX 2    // Bends it like glass or water.
#define BEHIND_NORMAL 3   // Only where the normal differs from the smooth surface.
#define BEHIND_OFFSET 4   // By a part of the picture.
// What one sees through the surface.
vec3 behind(View view, Surface surface, vec3 n) {
    vec2 place = gl_FragCoord.xy * view.behind.zw;
    const vec3 v = to_viewer();
#if BEHIND == BEHIND_INDEX
    // As if it was a solid piece, about as thick as the object.
    const vec3 inside = refract(-v, n, 1.0 / max(surface.refraction.x, 1.0));
    const vec3 size = object_size();
    const float way = 0.35 * min(min(max(size.x, size.y), max(size.y, size.z)), max(size.x, size.z));
    const vec4 clip = view.clip_from_world * vec4(in_position + inside * min(way, 2.0), 1.0);
    if (clip.w > 1e-4) {
        place = clip.xy / clip.w * 0.5 + 0.5;
    }
#elif BEHIND == BEHIND_NORMAL
    const vec3 change = n - normal_here;
    const vec4 from = view.clip_from_world * vec4(in_position, 1.0);
    const vec4 to = view.clip_from_world * vec4(in_position - change * (surface.refraction.x - 1.0), 1.0);
    place += (to.xy / max(to.w, 1e-4) - from.xy / max(from.w, 1e-4)) * 0.5;
#elif BEHIND == BEHIND_OFFSET
    place += surface.refraction;
#endif
    // Rough glass blurs.
    const float level = BEHIND == BEHIND_STRAIGHT ? 0.0 : sqrt(clamp(surface.roughness, 0.0, 1.0)) * 5.0;
    const vec2 edge = exp2(ceil(level)) * 0.5 / vec2(textureSize(behind_picture, 0));
    return textureLod(behind_picture,
                      clamp(place, 0.0, 1.0) * max(view.behind.xy - 2.0 * edge, 0.0) + edge, level).rgb;
}
#endif

void main() {
    const Object object = objects[in_object];
    const View view = views[constants.view_index];
    const Changes d = changes();
    Surface surface = calculated();
    // Where its details change a lot within a pixel, highlights would flicker. See lit().
    const vec3 across = dFdx(surface.normal);
    const vec3 down = dFdy(surface.normal);
    const float uneven = min(0.5 * (dot(across, across) + dot(down, down)), 0.4);
    surface.roughness =
        pow(clamp(pow(clamp(surface.roughness, 0.0, 1.0), 4.0) + uneven, 0.0, 1.0), 0.25);
#ifdef DEPTH_OFFSET
    const vec4 moved = view.clip_from_world *
                       vec4(in_position - to_viewer() * max(surface.depth_offset, 0.0), 1.0);
    gl_FragDepth = clamp(moved.z / max(moved.w, 1e-6), 0.0, 1.0);
#endif
    if (is_hole(surface)) {
        discard;
    }
    const float opacity = clamp(surface.opacity, 0.0, 1.0);
#if BLEND_MODE == BLEND_MODULATE
    // A filter in front of the picture. Light does not matter to it.
    out_colour = vec4(mix(vec3(1.0), surface.colour + surface.emission, opacity), 1.0);
#else
    vec3 light = surface.colour;
    if (object.normal_columns[0].w > 0.5) {
#if SHADING_MODEL == SHADING_UNLIT
        light = surface.emission;
        lit_shine = vec3(0.0);
        lit_normal = normal_here;
#else
        light = lit(view, surface, d);
#endif
        light = fit_to_screen(add_fog(view, light) * view.sky.w);
    }
#ifdef BEHIND
#if SHADING_MODEL == SHADING_THIN
    const vec3 shine = min(fit_to_screen(lit_shine * view.sky.w), light);
    out_colour = vec4(shine + (light - shine) * opacity +
                          behind(view, surface, lit_normal) * surface.subsurface * (1.0 - opacity),
                      1.0);
#else
    out_colour = vec4(mix(behind(view, surface, lit_normal), light, opacity), 1.0);
#endif
#elif BLEND_MODE == BLEND_TRANSLUCENT
    out_colour = vec4(light * opacity, opacity);
#elif BLEND_MODE == BLEND_ADDITIVE
    out_colour = vec4(light * opacity, 0.0);
#elif BLEND_MODE == BLEND_COMPOSITE
    out_colour = vec4(light, opacity);
#else
    out_colour = vec4(light, 1.0);
#endif
#endif
}
#endif
