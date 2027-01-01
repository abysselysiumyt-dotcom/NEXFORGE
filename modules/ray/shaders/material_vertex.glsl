// The vertex shader of materials that move their surface. Defines MATERIAL_SHADOW for shadows.
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"
#include "surface.glsl"

vec3 position_here;
vec3 normal_here;
vec3 colour_here;
vec2 uv_here;
uint object_here;
#include "material_inputs.glsl"
// There are no neighbouring pixels here to compare with.
#define texture(picture, place) textureLod(picture, place, 0.0)
#define texture_biased(picture, place, bias) textureLod(picture, place, 0.0)
#define dFdx(number) ((number) * 0.0)
#define dFdy(number) ((number) * 0.0)
#include "MATERIAL_CODE"

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec3 in_colour;
layout(location = 3) in vec2 in_uv;

layout(location = 0) centroid out vec3 out_position;
layout(location = 1) centroid out vec3 out_normal;
layout(location = 2) centroid out vec3 out_colour;
layout(location = 3) centroid out vec2 out_uv;
layout(location = 4) flat out uint out_object;

void main() {
    object_here = numbers[gl_InstanceIndex];
    const Object object = objects[object_here];
    const mat3 normals = mat3(
        object.normal_columns[0].xyz, object.normal_columns[1].xyz, object.normal_columns[2].xyz);
    position_here = (object.world_from_object * vec4(in_position, 1.0)).xyz;
    out_normal = normals * in_normal;
    normal_here = normalize(out_normal);
    colour_here = in_colour * object.colour.rgb;
    uv_here = in_uv;
    out_position = position_here + material_offset();
    out_colour = colour_here;
    out_uv = in_uv;
    out_object = object_here;
#ifdef MATERIAL_SHADOW
    gl_Position = views[constants.view_index].shadow_from_world[constants.cascade] *
                  vec4(out_position, 1.0);
#else
    gl_Position = views[constants.view_index].clip_from_world * vec4(out_position, 1.0);
#endif
}
