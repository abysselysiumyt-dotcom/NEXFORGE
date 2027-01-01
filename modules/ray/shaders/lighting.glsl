// The light that a surface sends to the viewer. Include scene.glsl, mesh_inputs.glsl and
// environment.glsl first.
#include "cloud_shape.glsl"

// How much things differ between neighbouring pixels. Has to be known before any branch.
struct Changes {
    vec3 dx;
    vec3 dy;
    vec2 uv_dx;
    vec2 uv_dy;
    vec3 normal_dx;
    vec3 normal_dy;
};
Changes changes() {
    return Changes(dFdx(in_position), dFdy(in_position), dFdx(in_uv), dFdy(in_uv), dFdx(in_normal),
                   dFdy(in_normal));
}

// The normal with the detail of a normal map, whose X goes right, Y up and Z out of the
// surface. The directions of the texture on the surface come from how position and coordinates
// change from pixel to pixel, so meshes need no tangents.
vec3 detailed_normal(vec3 normal, vec3 detail, vec3 dx, vec3 dy, vec2 uv_dx, vec2 uv_dy) {
    const float determinant = uv_dx.x * uv_dy.y - uv_dy.x * uv_dx.y;
    if (detail.xy == vec2(0.0) || abs(determinant) < 1e-20) {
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
    return normalize(normalize(tangent) * detail.x + normalize(up) * detail.y + normal * detail.z);
}

// Light from the direction, as a rough surface sees it: blurred between sky and ground.
vec3 surroundings(View view, vec3 direction, float roughness) {
    if (view.sun_light.w > 0.5) {
        return sky_light(direction, roughness * 6.0);
    }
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

// How much light one of the four shadow pictures lets through at a place in it.
float unshadowed_in(int cascade, vec3 place) {
    // The four are side by side in one picture, two by two.
    const vec2 corner = vec2(cascade & 1, cascade >> 1) * 0.5;
    const vec2 at = corner + (place.xy * 0.5 + 0.5) * 0.5;
    const vec2 texel = 1.0 / vec2(textureSize(shadow_picture, 0));
    // Each look blends four pixels, and together they change evenly along the edge. So it is
    // soft, without steps and without grain.
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        const vec2 offset = vec2(i & 3, i >> 2) - 1.5;
        sum += textureLod(shadow_picture, vec3(at + offset * texel, place.z), 0.0);
    }
    return sum / 16.0;
}

// How much of the light of the sun or the moon arrives, from 0 to 1.
float unshadowed(View view, vec3 position, vec3 normal, vec3 to_light) {
    const float slope = 1.0 - clamp(dot(normal, to_light), 0.0, 1.0);
    float lit = 1.0;
    float missing = 1.0; // How much of the answer is still to be found.
    for (int cascade = 0; cascade < 4 && missing > 0.0; ++cascade) {
        // Looks up a little above the surface, so that it does not shade itself.
        const float texel = view.shadow_texels[cascade];
        const vec3 lifted = position + normal * texel * (1.0 + 2.4 * slope);
        const vec3 place = (view.shadow_from_world[cascade] * vec4(lifted, 1.0)).xyz;
        const float edge = max(abs(place.x), abs(place.y));
        if (edge >= 0.985 || place.z <= 0.0 || place.z >= 1.0) {
            continue; // Not in this one, so try the next larger one.
        }
        // Blends into the next one, and the last one into light.
        const float part = missing * (1.0 - smoothstep(0.85, 0.985, edge));
        lit -= part * (1.0 - unshadowed_in(cascade, place));
        missing -= part;
        if (missing < 0.01) {
            break;
        }
    }
    return lit;
}

vec3 lit(View view, Surface surface, Changes d) {
    const float metallic = clamp(surface.metallic, 0.0, 1.0);
    // A perfect mirror would only show point lights by chance.
    float roughness = clamp(surface.roughness, 0.045, 1.0);
    // Where a surface bends a lot within one pixel, its highlights would flicker. A rougher
    // one has the same light, spread evenly. After Kaplanyan et al., "Filtering
    // Distributions of Normals for Shading Antialiasing", 2016.
    const float bend = 0.5 * (dot(d.normal_dx, d.normal_dx) + dot(d.normal_dy, d.normal_dy));
    roughness = pow(clamp(pow(roughness, 4.0) + min(bend, 0.18), 0.0, 1.0), 0.25);
    const vec3 diffuse = surface.colour * (1.0 - metallic);
    const vec3 f0 = mix(vec3(0.04), surface.colour, metallic);

    const vec3 smooth_normal = normalize(gl_FrontFacing ? in_normal : -in_normal);
    const vec3 n = detailed_normal(smooth_normal, surface.normal, d.dx, d.dy, d.uv_dx, d.uv_dy);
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
    light *= surface.occlusion;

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
        if (dot(source.strength.rgb, vec3(1.0)) <= 0.0) {
            continue;
        }
        float arriving = view.lights.x + i == view.lights.z
                             ? unshadowed(view, in_position, smooth_normal, l)
                             : 1.0;
        if (view.fog.w > 0.0 && source.position.w < 0.5 && arriving > 0.0) {
            arriving *= mix(1.0, through_clouds(view, in_position, l), view.fog.w);
        }
        if (arriving <= 0.0) {
            continue;
        }
        const vec3 h = normalize(v + l);
        const float edge = pow(1.0 - clamp(dot(v, h), 0.0, 1.0), 5.0);
        const vec3 fresnel = f0 + (1.0 - f0) * edge;
        const float n_dot_h = clamp(dot(n, h), 0.0, 1.0);
        const vec3 reflected =
            diffuse * (1.0 - fresnel) + fresnel * highlight(roughness, n_dot_v, n_dot_l, n_dot_h);
        const float falloff = source.position.w > 0.5 ? 1.0 / distance_squared : 1.0;
        light += reflected * source.strength.rgb * (falloff * n_dot_l * arriving);
    }

    // Linear light. The sRGB render target encodes it for display.
    light += surface.emission;
    if (view.fog.x > 0.0) {
        const vec3 from_eye = in_position - view.eye.xyz * view.eye.w;
        const float clear = through_fog(view, view.eye.xyz * view.eye.w, -v,
                                        view.eye.w > 0.5 ? length(from_eye) : 0.0);
        light = mix(fog_light(view, -v), light, clear);
    }
    return fit_to_screen(light * view.sky.w);
}
