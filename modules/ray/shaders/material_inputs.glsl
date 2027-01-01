// What a material made of nodes can use, in the fragment and in the vertex shader. Define before:
// position_here, normal_here, colour_here, uv_here and object_here.

layout(set = 0, binding = 5, std430) readonly buffer Values { vec4 values[]; };
// As many as max_material_pictures.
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

vec4 value(int number) { return values[uint(objects[object_here].emission.w) + uint(number)]; }
vec2 surface_uv() { return uv_here; }
vec3 surface_position() { return position_here; }
vec3 surface_normal() { return normal_here; }
// On the object, but in metres.
vec3 object_size() {
    const mat4 world = objects[object_here].world_from_object;
    return vec3(length(world[0].xyz), length(world[1].xyz), length(world[2].xyz));
}
vec3 object_position() {
    const mat4 world = objects[object_here].world_from_object;
    return (inverse(world) * vec4(position_here, 1.0)).xyz * object_size();
}
vec3 object_centre() { return objects[object_here].world_from_object[3].xyz; }
vec3 object_colour() { return colour_here; }
float seconds() { return views[constants.view_index].ground.w; }
vec3 to_viewer() {
    const vec4 eye = views[constants.view_index].eye;
    return normalize(eye.xyz - position_here * eye.w);
}
vec3 camera_position() { return views[constants.view_index].eye.xyz * views[constants.view_index].eye.w; }
float camera_distance() { return distance(camera_position(), position_here); }
// From 0 to 1, from the top left.
vec2 screen_position() {
    const vec4 clip = views[constants.view_index].clip_from_world * vec4(position_here, 1.0);
    return clip.xy / max(clip.w, 1e-6) * 0.5 + 0.5;
}
