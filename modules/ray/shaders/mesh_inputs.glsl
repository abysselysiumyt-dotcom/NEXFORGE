// What the fragment shaders of meshes get from mesh_vertex.glsl, and the surface they make of it.

// Taken inside of the triangle, also where only a part of a pixel is.
layout(location = 0) centroid in vec3 in_position;
layout(location = 1) centroid in vec3 in_normal;
layout(location = 2) centroid in vec3 in_colour;
layout(location = 3) centroid in vec2 in_uv;
layout(location = 4) flat in uint in_object;

// How a surface reacts to light at one point.
struct Surface {
    vec3 colour; // Linear light.
    float metallic;
    float roughness;
    vec3 emission;
    vec3 normal; // Seen from the surface: X goes right, Y up, and Z out of it.
    float occlusion;
    float opacity;
};
