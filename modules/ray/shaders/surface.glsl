// How a surface reacts to light at one point. Directions are seen from the surface, unless a
// material says otherwise: X goes right along the texture, Y up, and Z out of it.
struct Surface {
    vec3 colour; // Linear light.
    float metallic;
    float specular; // 0.5 mirrors 4% of the light, as most things do.
    float roughness;
    float anisotropy; // From -1 to 1: stretches highlights along or across the tangent.
    vec3 emission;
    float opacity;
    float mask; // Holes, where it is below a limit.
    vec3 normal;
    vec3 tangent;
    vec3 subsurface; // Light that went through. Cloth: its fuzz. Glass: its tint.
    float custom;    // How much clear coat or cloth.
    float custom2;   // The roughness of the clear coat.
    float occlusion;
    vec2 refraction;
    float depth_offset; // In metres, away from the camera.
};
Surface plain_surface() {
    return Surface(vec3(0.8), 0.0, 0.5, 0.6, 0.0, vec3(0.0), 1.0, 1.0, vec3(0.0, 0.0, 1.0),
                   vec3(1.0, 0.0, 0.0), vec3(0.0), 0.0, 0.1, 1.0, vec2(1.0), 0.0);
}
