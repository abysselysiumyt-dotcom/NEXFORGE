// What one sees through water. Include scene.glsl and water.glsl first.
#define ENVIRONMENT_SET 1
#include "environment.glsl"
#include "surface.glsl"

// lighting.glsl is made for meshes, and looks at these.
vec3 in_position;
#define in_normal vec3(0.0, 1.0, 0.0)
#define in_uv vec2(0.0)
#include "lighting.glsl"

const float very_far = 1.0e6;

// The colour on the screen.
vec3 shown(View view, vec3 light) { return fit_to_screen(max(light, 0.0) * view.sky.w); }

vec2 screen_size(View view) { return 1.0 / view.behind.zw; }

// How far it is to what is solid at a place of the picture, from `from` along `direction`.
float distance_to_solid(View view, vec2 place, vec3 from, vec3 direction) {
    const vec2 size = screen_size(view);
    const float depth =
        texelFetch(behind_depth, ivec2(clamp(place * size, vec2(0.0), size - 1.0)), 0).r;
    if (depth <= 0.0) {
        return very_far; // Only the sky.
    }
    const vec4 a = view.clip_from_world * vec4(from, 1.0);
    const vec4 b = view.clip_from_world * vec4(direction, 0.0);
    return (depth * a.w - a.z) / (b.z - depth * b.w);
}

vec3 picture_behind(View view, vec2 place, float level) {
    const vec2 edge = exp2(ceil(level)) * 0.5 / vec2(textureSize(behind_picture, 0));
    return textureLod(behind_picture,
                      clamp(place, 0.0, 1.0) * max(view.behind.xy - 2.0 * edge, 0.0) + edge, level)
        .rgb;
}

// Where a ray that starts in the water leaves it, without waves.
float way_through(Water water, vec3 from, vec3 direction) {
    const vec2 place = to_local(water, from.xz);
    const vec2 to = to_local(water, from.xz + direction.xz) - place;
    const float above = water.centre.y + water.look.z * 0.5 - from.y;
    float way = direction.y > 1e-5 ? max(above, 0.0) / direction.y : very_far;
    if (water.counts.y == 1u) {
        return way;
    }
    if (direction.y < -1e-5) {
        way = min(way, max(from.y - water.centre.y + water.centre.w, 0.0) / -direction.y);
    }
    for (int i = 0; i < 2; ++i) {
        if (abs(to[i]) > 1e-5) {
            way = min(way, max((water.area[2 + i] * sign(to[i]) - place[i]) / to[i], 0.0));
        }
    }
    return way;
}

// How much of each colour is left after so many metres.
vec3 left_after(Water water, float metres) {
    // The colour of water is what it swallows least.
    const vec3 colour = water.colour.rgb / max(max(water.colour.r, water.colour.g),
                                               max(water.colour.b, 1e-4));
    return exp(-(1.7 - 1.15 * colour) * metres / water.colour.w);
}

// The light in the water, and that of the strongest lamp far away, which is the sun.
struct Daylight {
    vec3 around;
    vec3 sun;
    vec3 to_sun;
};
Daylight daylight(View view, vec3 position) {
    Daylight result = Daylight(surroundings(view, vec3(0.0, 1.0, 0.0), 1.0), vec3(0.0),
                               vec3(0.0, 1.0, 0.0));
    float strongest = 0.0;
    for (uint i = 0u; i < view.lights.y; ++i) {
        const Light source = lights[view.lights.x + i];
        const float strength = dot(source.strength.rgb, vec3(1.0));
        if (source.position.w > 0.5 || strength <= strongest) {
            continue;
        }
        strongest = strength;
        result.to_sun = normalize(source.position.xyz);
        result.sun = source.strength.rgb;
        if (view.lights.x + i == view.lights.z) {
            result.sun *= unshadowed(view, position, vec3(0.0, 1.0, 0.0), result.to_sun);
        }
        if (view.fog.w > 0.0) {
            result.sun *= mix(1.0, through_clouds(view, position, result.to_sun), view.fog.w);
        }
    }
    return result;
}

// What deep water sends back.
vec3 deep_light(Water water, Daylight day) {
    return water.colour.rgb * (day.around + day.sun * max(day.to_sun.y, 0.0) * 0.8);
}

// The bright net that waves throw on the ground.
float light_net(View view, Water water, vec3 place, vec3 to_sun) {
    const float deep = water.centre.y - place.y;
    if (water.look.w <= 0.0 || deep <= 0.0 || to_sun.y <= 0.05) {
        return 1.0;
    }
    const vec2 p = place.xz + to_sun.xz / to_sun.y * deep;
    const float t = view.ground.w * 0.045;
    // Two patterns of cells that change against each other. Their edges are the lines.
    const float a = textureLod(cloud_noise, vec3(p * 0.16, t), 0.0).g;
    const float b = textureLod(cloud_noise, vec3(p.yx * 0.19 + 0.37, 0.5 - t * 1.3), 0.0).g;
    const float web = pow(clamp(1.0 - min(a, b), 0.0, 1.0), 5.0) * 3.2;
    const float strength = water.look.w * smoothstep(0.0, 0.5, deep) * exp(-deep * 0.18);
    return mix(1.0, 0.72 + web, strength * 0.8);
}
