// The frame around a material that was made from nodes. shader_compiler.cpp puts the code of the
// material where MATERIAL_CODE is included. That defines
//     void material(inout Surface surface)
// Defines MATERIAL_SHADOW for the version that only leaves holes in shadows.
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#include "mesh_inputs.glsl"

layout(set = 0, binding = 5, std430) readonly buffer Values { vec4 values[]; };
// As many as max_pictures in material_store.hpp.
layout(set = 1, binding = 0) uniform sampler2D picture_0;
layout(set = 1, binding = 1) uniform sampler2D picture_1;
layout(set = 1, binding = 2) uniform sampler2D picture_2;
layout(set = 1, binding = 3) uniform sampler2D picture_3;
layout(set = 1, binding = 4) uniform sampler2D picture_4;
layout(set = 1, binding = 5) uniform sampler2D picture_5;
layout(set = 1, binding = 6) uniform sampler2D picture_6;
layout(set = 1, binding = 7) uniform sampler2D picture_7;
layout(set = 1, binding = 8) uniform sampler2D picture_8;
layout(set = 1, binding = 9) uniform sampler2D picture_9;
layout(set = 1, binding = 10) uniform sampler2D picture_10;
layout(set = 1, binding = 11) uniform sampler2D picture_11;

// What a material can use besides its pictures.
vec4 value(int number) { return values[uint(objects[in_object].emission.w) + uint(number)]; }
vec2 surface_uv() { return in_uv; }
vec3 surface_position() { return in_position; }
vec3 surface_normal() { return normalize(gl_FrontFacing ? in_normal : -in_normal); }
// On the object, but in metres.
vec3 object_position() {
    const mat4 world = objects[in_object].world_from_object;
    return (inverse(world) * vec4(in_position, 1.0)).xyz *
           vec3(length(world[0].xyz), length(world[1].xyz), length(world[2].xyz));
}
vec3 object_colour() { return in_colour; }
float seconds() { return views[constants.view_index].ground.w; }
vec3 to_viewer() {
    const vec4 eye = views[constants.view_index].eye;
    return normalize(eye.xyz - in_position * eye.w);
}

#include "MATERIAL_CODE"

Surface calculated() {
    Surface surface =
        Surface(vec3(0.8), 0.0, 0.6, vec3(0.0), vec3(0.0, 0.0, 1.0), 1.0, 1.0);
    material(surface);
    return surface;
}

#ifdef MATERIAL_SHADOW
void main() {
    if (calculated().opacity < objects[in_object].colour.w) {
        discard;
    }
}
#else
#define ENVIRONMENT_SET 2
#include "environment.glsl"
#include "lighting.glsl"
layout(location = 0) out vec4 out_colour;

void main() {
    const Object object = objects[in_object];
    const Changes d = changes();
    Surface surface = calculated();
    // Where its details change a lot within a pixel, highlights would flicker. See lit().
    const vec3 across = dFdx(surface.normal);
    const vec3 down = dFdy(surface.normal);
    const float uneven = min(0.5 * (dot(across, across) + dot(down, down)), 0.4);
    surface.roughness =
        pow(clamp(pow(clamp(surface.roughness, 0.0, 1.0), 4.0) + uneven, 0.0, 1.0), 0.25);
    if (surface.opacity < object.colour.w) {
        discard;
    }
    if (object.normal_columns[0].w < 0.5) {
        out_colour = vec4(surface.colour, 1.0);
        return;
    }
    out_colour = vec4(lit(views[constants.view_index], surface, d), 1.0);
}
#endif
