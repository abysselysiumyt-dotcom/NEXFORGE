// What a frame draws, shared by the shaders that need it.
// Must match the structures in scene_buffers.hpp.

struct View {
    mat4 clip_from_world;
    vec4 rays[3]; // The camera sees x and y, from -1 to 1, in the direction [0]x + [1]y + [2].
    vec4 eye; // w is 0 for a parallel projection; then this is the direction to the viewer.
    vec4 sky; // w is the exposure.
    vec4 ground; // w is the time in seconds, for materials that move.
    uvec4 lights; // The first one, how many, and which one has shadows (or no_light).
    vec4 background;    // Behind everything, without a sky.
    vec4 sun_direction; // To the sun. w is 1 if there is one.
    vec4 sun_light;     // Above the air. w is 1 if there is a sky at all.
    vec4 moon_direction;
    vec4 moon_light;    // w is the brightness of the sky.
    vec4 sun_colour;    // What is left of it below the air. w is the brightness of the stars.
    vec4 moon_colour;
    vec4 clouds;        // Coverage, density, bottom and thickness in km. No density: no clouds.
    vec4 cloud_picture; // How far they have drifted in km, and the part of the picture in use.
    vec4 fog;           // Density per metre, how fast it gets thinner with height, how dark the night is,
                        // and how strong the shadows of clouds are.
    vec4 fog_colour;
    mat4 shadow_from_world[4];
    vec4 shadow_texels; // The size of one, in metres, for each of the four.
    vec4 behind; // xy: the part of the picture of what is behind that is in use. zw: 1 / size.
};

struct Object {
    mat4 world_from_object;
    vec4 normal_columns[3]; // The first w is 1 for lit objects, 0 for unlit ones.
    vec4 colour;            // w is the alpha cutoff.
    vec4 emission; // w is the first of its numbers in Values.
    vec4 surface; // Metallic, roughness, normal strength, occlusion strength.
};

struct Light {
    vec4 position; // w is 0 for a directional light; then this is the direction to it.
    vec4 strength;
};

layout(set = 0, binding = 0, std430) readonly buffer Views { View views[]; };
layout(set = 0, binding = 1, std430) readonly buffer Objects { Object objects[]; };
layout(set = 0, binding = 2, std430) readonly buffer Lights { Light lights[]; };
// Which object each instance is.
layout(set = 0, binding = 3, std430) readonly buffer Numbers { uint numbers[]; };

#ifndef OWN_CONSTANTS
layout(push_constant) uniform Constants {
    uint view_index;
    uint cascade; // Only for shadows.
} constants;
#endif
