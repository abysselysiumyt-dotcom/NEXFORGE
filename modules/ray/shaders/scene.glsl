// What a frame draws, shared by the shaders that need it.
// Must match the structures in scene_buffers.hpp.

struct View {
    mat4 clip_from_world;
    vec4 eye; // w is 0 for a parallel projection; then this is the direction to the viewer.
    vec4 sky; // w is the exposure.
    vec4 ground;
    uvec4 lights; // The first one, and how many.
};

struct Object {
    mat4 world_from_object;
    vec4 normal_columns[3]; // The first w is 1 for lit objects, 0 for unlit ones.
    vec4 colour;            // w is the alpha cutoff.
    vec4 emission;
    vec4 surface; // Metallic, roughness, normal strength, occlusion strength.
};

struct Light {
    vec4 position; // w is 0 for a directional light; then this is the direction to it.
    vec4 strength;
};

layout(set = 0, binding = 0, std430) readonly buffer Views { View views[]; };
layout(set = 0, binding = 1, std430) readonly buffer Objects { Object objects[]; };
layout(set = 0, binding = 2, std430) readonly buffer Lights { Light lights[]; };

layout(push_constant) uniform Constants { uint view_index; } constants;
