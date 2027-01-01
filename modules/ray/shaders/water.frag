// SPDX-License-Identifier: Apache-2.0
#version 460
#extension GL_GOOGLE_include_directive : require
#define OWN_CONSTANTS
#include "scene.glsl"
#include "water.glsl"
#include "water_light.glsl"

layout(location = 0) in vec3 position_here;
layout(location = 1) in vec2 rest_here;
layout(location = 2) flat in uint side_here;
layout(location = 0) out vec4 out_colour;

float view_time;

struct Shape {
    vec3 normal;
    float uneven; // How much the slopes differ within a pixel.
    float height;
    float folded; // 0 on crests that are about to break, 1 on a flat surface.
};

Shape shape_at(Water water, float pixel) {
    vec3 along = vec3(1.0, 0.0, 0.0);
    vec3 across = vec3(0.0, 0.0, 1.0);
    Shape shape = Shape(vec3(0.0, 1.0, 0.0), 0.0, 0.0, 1.0);
    // Wind comes in gusts. Without them, small waves would look like the teeth of a comb.
    const float patch_size = 6.2831853 / length(water.waves[0].xy) * 2.5;
    const vec4 gusts = textureLod(cloud_noise, vec3(rest_here / patch_size, view_time * 0.01), 1.0);
    const vec4 eddies = textureLod(cloud_noise, vec3(rest_here.yx / patch_size * 3.7, view_time * 0.02), 0.0);
    const float gust = clamp(gusts.g * 1.5 + eddies.g * 0.9 - 0.55, 0.15, 1.8);
    for (uint i = 0u; i < wave_count; ++i) {
        vec4 wave = water.waves[i];
        if (i >= tall_wave_count) {
            wave.z *= gust;
        }
        const float k = length(wave.xy);
        const vec2 to = wave.xy / k;
        // Waves that are smaller than a pixel only make it rougher.
        const float seen = smoothstep(2.0, 6.0, 6.2831853 / (k * pixel));
        const float steep = k * wave.z;
        shape.uneven += 0.5 * steep * steep * (1.0 - seen * seen);
        const float angle = dot(wave.xy, rest_here) + wave.w;
        const float up = wave.z * seen * cos(angle);
        const float side = wave.z * seen * sin(angle);
        const float pinch = i < tall_wave_count ? water.look.y : 0.0;
        shape.height += up;
        along += vec3(-pinch * to.x * wave.x * up, -wave.x * side, -pinch * to.y * wave.x * up);
        across += vec3(-pinch * to.x * wave.y * up, -wave.y * side, -pinch * to.y * wave.y * up);
    }
    shape.normal = cross(across, along);
    shape.folded = shape.normal.y;
    shape.normal = normalize(shape.normal);
    return shape;
}

// Follows a mirrored ray through the picture. w says how sure it is.
vec4 mirrored_picture(View view, Water water, vec3 from, vec3 direction, float noise) {
    const int steps = int(water.mirror_steps);
    const vec3 eye = view.eye.xyz;
    const float start = view.eye.w > 0.5 ? length(from - eye) : 20.0;
    float last = 0.0;
    bool in_front = true; // So was the step before. Otherwise it only comes out from behind something.
    float way = start * 0.02 * (0.5 + noise) + 0.02;
    for (int i = 0; i < steps; ++i) {
        const vec3 there = from + direction * way;
        const vec4 clip = view.clip_from_world * vec4(there, 1.0);
        if (clip.w <= 1e-4) {
            return vec4(0.0);
        }
        const vec2 place = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(place, vec2(0.0))) || any(greaterThan(place, vec2(1.0)))) {
            return vec4(0.0);
        }
        const vec3 ray = view.eye.w > 0.5 ? normalize(there - eye) : -eye;
        const float solid = distance_to_solid(view, place, there, ray); // Below 0: in front.
        if (in_front && solid < 0.0 && solid > -(way - last) * 1.5 - 0.15) {
            // Between the last two steps. Looks closer.
            float low = last;
            float high = way;
            vec2 found = place;
            for (int k = 0; k < 5; ++k) {
                const float middle = 0.5 * (low + high);
                const vec3 p = from + direction * middle;
                const vec4 c = view.clip_from_world * vec4(p, 1.0);
                found = c.xy / c.w * 0.5 + 0.5;
                const vec3 r = view.eye.w > 0.5 ? normalize(p - eye) : -eye;
                if (distance_to_solid(view, found, p, r) < 0.0) {
                    high = middle;
                } else {
                    low = middle;
                }
            }
            const vec2 edge = smoothstep(vec2(0.0), vec2(0.08), found) *
                              smoothstep(vec2(0.0), vec2(0.08), 1.0 - found);
            return vec4(picture_behind(view, found, 0.0), edge.x * edge.y);
        }
        in_front = solid >= 0.0;
        last = way;
        way = way * 1.28 + 0.03;
    }
    return vec4(0.0);
}

void main() {
    const View view = views[constants.view_index];
    const Water water = waters[constants.water_index];
    in_position = position_here;
    view_time = view.ground.w;
    const vec3 v = normalize(view.eye.xyz - in_position * view.eye.w);
    const float from_eye = view.eye.w > 0.5 ? length(in_position - view.eye.xyz) : 0.0;
    const vec2 dx = dFdx(rest_here);
    const vec2 dy = dFdy(rest_here);
    const float pixel = max(sqrt(length(dx) * length(dy)), max(length(dx), length(dy)) * 0.35);
    vec3 flat_normal = normalize(cross(dFdx(position_here), dFdy(position_here)));

    Shape shape = shape_at(water, pixel);
    const vec4 ripple = ripple_at(water, to_local(water, rest_here));
    vec3 n = shape.normal;
    bool below = false;
    if (side_here == 0u) {
        n = normalize(n - vec3(ripple.y, 0.0, ripple.z) * n.y);
        flat_normal *= flat_normal.y < 0.0 ? -1.0 : 1.0;
        below = dot(flat_normal, v) < 0.0;
    } else if (side_here == 5u) {
        n = vec3(0.0, -1.0, 0.0);
    } else {
        const float s = (side_here & 1u) == 1u ? 1.0 : -1.0;
        const vec2 out_of = side_here < 3u ? vec2(0.0, s) : vec2(s, 0.0);
        const vec2 world = turn_to_world(water, out_of);
        n = vec3(world.x, 0.0, world.y);
    }
    if (side_here != 0u && dot(n, v) <= 0.0) {
        discard; // The far sides, seen from inside. What is behind them is there already.
    }
    const vec2 here = gl_FragCoord.xy * view.behind.zw;
    // From below, light comes from everywhere, also where there is shade above.
    const Daylight day = daylight(view, below ? view.eye.xyz : in_position);

    if (below) {
        // From below one sees the sky in a round window, and a mirror around it.
        n = -n;
        if (dot(n, v) < 0.02) {
            n = normalize(n + v * (0.02 - dot(n, v)));
        }
        const vec3 up = refract(-v, n, 1.33);
        vec3 light = deep_light(water, day) * 0.9;
        vec3 colour = shown(view, light);
        if (dot(up, up) > 0.0) {
            const float leaves = pow(1.0 - clamp(dot(-n, up), 0.0, 1.0), 5.0);
            const float solid = distance_to_solid(view, here + n.xz * 0.06, in_position, -v);
            const vec3 sky = view.sun_light.w > 0.5 ? surroundings(view, up, 0.1) : view.sky.rgb;
            const float glint = pow(max(dot(up, day.to_sun), 0.0), 600.0) * 30.0;
            const vec3 window = solid > 0.0 && solid < very_far
                                    ? picture_behind(view, here + n.xz * 0.06, 0.0)
                                    : shown(view, sky + day.sun * glint);
            colour = mix(window, colour, leaves);
        }
        const vec3 left = left_after(water, from_eye);
        const float rise = 1.1 - 0.6 * v.y;
        const float towards = pow(max(dot(-v, day.to_sun), 0.0), 6.0);
        out_colour = vec4(colour * left + shown(view, deep_light(water, day) * (rise + towards) *
                                                          (1.0 - left)),
                          1.0);
        return;
    }

    if (dot(n, v) < 0.04) {
        n = normalize(n + v * (0.04 - dot(n, v)));
    }
    const float n_dot_v = clamp(dot(n, v), 1e-3, 1.0);

    // Through the surface.
    const float straight = distance_to_solid(view, here, in_position, -v);
    const vec3 inside = refract(-v, n, 1.0 / 1.33);
    const float end = way_through(water, in_position, -v);
    float way = clamp(min(straight, end), 0.0, very_far);
    vec2 place = here;
    float solid = straight;
    float guess = min(way, 3.0);
    float hidden = -1.0; // So far is too far.
    float good = 0.0;
    for (int i = 0; i < 8; ++i) {
        const vec4 clip = view.clip_from_world * vec4(in_position + inside * guess, 1.0);
        if (clip.w <= 1e-4) {
            break;
        }
        // Bends only if it would not show something in front of the water.
        const vec2 bent = clip.xy / clip.w * 0.5 + 0.5;
        const float there = distance_to_solid(view, bent, in_position, -v);
        if (there <= 0.02 || any(lessThan(bent, vec2(0.0))) || any(greaterThan(bent, vec2(1.0)))) {
            hidden = guess; // Hidden behind something. Bends less.
            guess = 0.5 * (good + hidden);
            continue;
        }
        place = bent;
        solid = there;
        way = min(solid, end);
        if (hidden > 0.0 && way > guess) {
            good = guess;
            guess = 0.5 * (good + hidden);
        } else if (way < guess * 0.98) {
            guess = 0.5 * (guess + way); // It is not that deep there, so looks again.
        } else {
            break;
        }
    }
    if (hidden > 0.0) {
        // Keeps away from the edge of what hides it, where pixels are a mixture of both.
        const vec2 back = (here - place) * screen_size(view);
        const float pixels = length(back);
        if (pixels > 0.01) {
            place += back * min(3.0 / pixels, 1.0) * view.behind.zw;
            const float there = distance_to_solid(view, place, in_position, -v);
            solid = there > 0.0 ? there : solid;
            way = min(solid, end);
        }
    }
    const vec3 ground = in_position - v * solid;
    const float deep = max(water.centre.y + shape.height - ground.y, 0.0);
    vec3 under = picture_behind(view, place, hidden > 0.0 ? 0.0 : clamp(way / water.colour.w, 0.0, 2.0));
    vec3 left = left_after(water, way);
    if (solid < end + 0.01) {
        under *= light_net(view, water, ground, day.to_sun);
        left *= left_after(water, deep * 0.5);
    }
    // Light shines through the crests of waves when the sun is behind them.
    const float crest = clamp(shape.height / max(water.look.z, 0.05) + 0.2, 0.0, 1.0);
    const float through = pow(clamp(dot(-v, normalize(vec3(day.to_sun.x, 0.1, day.to_sun.z))), 0.0, 1.0), 3.0);
    vec3 own = deep_light(water, day) * (1.0 - left) * (side_here == 0u ? 0.7 + 0.5 * crest : 1.0) +
               water.colour.rgb * day.sun * (crest * through * 1.2 * (side_here == 0u ? 1.0 : 0.0));

    // On the surface.
    const float roughness = pow(clamp(pow(0.07, 4.0) + shape.uneven, 0.0, 0.4), 0.25);
    const vec2 part = mirrored_part(roughness, n_dot_v);
    const float fresnel = clamp(0.02 * part.x + part.y, 0.0, 1.0);
    vec3 mirrored = reflect(-v, n);
    if (side_here == 0u) {
        mirrored.y = max(abs(mirrored.y), 0.01 + roughness * 0.2);
        mirrored = normalize(mirrored);
    }
    const vec4 seen = water.mirror_steps > 0u
                          ? mirrored_picture(view, water, in_position, mirrored,
                                             scatter_noise(gl_FragCoord.xy)) *
                                vec4(vec3(1.0), 1.0 - smoothstep(0.35, 0.7, roughness))
                          : vec4(0.0);
    own *= 1.0 - fresnel;
    own += surroundings(view, mirrored, roughness) * fresnel * (1.0 - seen.w);
    for (uint i = 0u; i < view.lights.y; ++i) {
        const Light source = lights[view.lights.x + i];
        const vec3 to_light = source.position.xyz - in_position * source.position.w;
        const vec3 l = normalize(to_light);
        const float n_dot_l = dot(n, l);
        if (n_dot_l <= 0.0) {
            continue;
        }
        const bool sun = source.position.w < 0.5 && l == day.to_sun;
        const vec3 strength =
            sun ? day.sun : source.strength.rgb / (source.position.w > 0.5 ? dot(to_light, to_light) : 1.0);
        const vec3 h = normalize(v + l);
        const float edge = 0.02 + 0.98 * pow(1.0 - clamp(dot(v, h), 0.0, 1.0), 5.0);
        own += strength * (edge * n_dot_l *
                           min(highlight(max(roughness, 0.12), n_dot_v, n_dot_l, clamp(dot(n, h), 0.0, 1.0)), 400.0));
    }

    // Foam: where the water gets shallow, on crests that are about to break, and in splashes.
    float foam = 0.0;
    if (side_here == 0u) {
        const float touch = straight < end ? clamp(straight * min(1.0, 3.0 * max(v.y, 0.0)), 0.0, 10.0) : 10.0;
        const float width = 0.12 + 0.6 * min(water.look.z, 1.5);
        foam = (1.0 - smoothstep(0.0, width, touch)) * 0.85;
        foam = max(foam, 1.0 - smoothstep(0.42, 0.84, shape.folded));
        foam *= 0.25 + 0.75 * water.look.x;
        foam = water.look.x > 0.0 ? max(foam, ripple.w * (0.65 + 0.35 * water.look.x)) : 0.0;
    }
    vec3 bubbles = vec3(0.0);
    if (foam > 0.005) {
        const float t = view.ground.w;
        const vec2 p = rest_here;
        const float large = textureLod(cloud_noise, vec3(p * 0.11 + t * 0.004, t * 0.013), 0.0).g;
        const vec2 bent = p.yx + large * 0.9;
        const float fine = textureLod(cloud_noise, vec3(bent * 0.43 - t * 0.006, t * 0.021), 0.0).b * 0.55 +
                           textureLod(cloud_noise, vec3(bent.yx * 0.71, t * 0.03), 0.0).a * 0.45;
        // Seen from far away, bubbles become an even grey.
        const float pattern = mix((1.0 - large) * 0.55 + (1.0 - fine) * 0.65, 0.55, clamp(pixel * 0.7, 0.0, 1.0));
        foam = smoothstep(1.0 - foam, 1.3 - foam, clamp((pattern - 0.35) * 2.1, 0.0, 1.0));
        bubbles = (day.around * 0.75 + day.sun * max(dot(n, day.to_sun), 0.0) * 0.7) * 0.9;
    }

    const float clear = through_fog(view, view.eye.xyz * view.eye.w, -v, from_eye);
    own = mix(own, bubbles, foam);
    own = own * clear + (clear < 1.0 ? fog_light(view, -v) * (1.0 - clear) : vec3(0.0));
    const float rest = clear * (1.0 - foam);
    out_colour = vec4(under * left * ((1.0 - fresnel) * rest) + shown(view, own) +
                          seen.rgb * (seen.w * fresnel * rest),
                      1.0);
}
