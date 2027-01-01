// The air, seen from anywhere in it. Include scene.glsl first, and define ENVIRONMENT_SET.

layout(set = ENVIRONMENT_SET, binding = 0) uniform sampler2D sky_picture;
layout(set = ENVIRONMENT_SET, binding = 1) uniform sampler3D cloud_noise;
layout(set = ENVIRONMENT_SET, binding = 2) uniform sampler2DShadow shadow_picture;
layout(set = ENVIRONMENT_SET, binding = 3) uniform sampler2D cloud_picture;
// Everything that is not transparent, for glass that bends what is behind it.
layout(set = ENVIRONMENT_SET, binding = 4) uniform sampler2D behind_picture;
// How far away it is, in the same part of the picture. Only for water.
layout(set = ENVIRONMENT_SET, binding = 5) uniform sampler2D behind_depth;

const float pi = 3.14159265;
const uint no_light = 0xFFFFFFFFu;

// The sky picture has all directions around the viewer. Its rows are closer together at the
// horizon, where the sky changes most.
vec2 sky_place(vec3 direction) {
    const float height = asin(clamp(direction.y, -1.0, 1.0)) / (0.5 * pi);
    return vec2(atan(direction.x, direction.z) / (2.0 * pi) + 0.5,
                0.5 - 0.5 * sign(height) * sqrt(abs(height)));
}

vec3 sky_direction(vec2 place) {
    const float row = 1.0 - 2.0 * place.y;
    const float height = sign(row) * row * row * 0.5 * pi;
    const float around = (place.x - 0.5) * 2.0 * pi;
    return vec3(sin(around) * cos(height), sin(height), cos(around) * cos(height));
}

vec3 sky_light(vec3 direction, float level) {
    return textureLod(sky_picture, sky_place(direction), level).rgb;
}

// The light of the fog in a direction. Fog hides details, so this is blurred.
vec3 fog_light(View view, vec3 direction) {
    if (view.sun_light.w < 0.5) {
        return view.fog_colour.rgb * view.sky.rgb;
    }
    // Fog is lit from all around, and most of what one sees of it is near the horizon.
    const vec3 flat_direction = normalize(vec3(direction.x, max(direction.y, 0.02) * 0.5 + 0.03,
                                               direction.z));
    vec3 light = sky_light(flat_direction, 2.0);
    // It glows around the sun.
    const float towards = max(dot(direction, view.sun_direction.xyz), 0.0);
    light += view.sun_colour.rgb * (0.10 * pow(towards, 8.0) + 0.25 * pow(towards, 64.0));
    return view.fog_colour.rgb * light;
}

// How much light gets through the fog along a ray. The fog gets thinner with height.
float through_fog(View view, vec3 from, vec3 direction, float distance_along) {
    if (view.fog.x <= 0.0) {
        return 1.0;
    }
    const float k = view.fog.y;
    const float here = view.fog.x * exp(-clamp(k * from.y, -20.0, 60.0));
    const float rise = k * direction.y;
    const float steep = rise * distance_along;
    float depth;
    if (abs(steep) < 1e-3) {
        depth = here * distance_along;
    } else {
        depth = here * (1.0 - exp(-clamp(steep, -20.0, 60.0))) / rise;
    }
    return exp(-min(depth, 60.0));
}

// Fits bright light into what a screen can show. Leaves colours below 0.76 nearly as they
// are. This is the "Khronos PBR Neutral" tone mapper.
vec3 fit_to_screen(vec3 colour) {
    const float start = 0.8 - 0.04;
    const float desaturation = 0.15;
    const float low = min(colour.r, min(colour.g, colour.b));
    colour -= low < 0.08 ? low - 6.25 * low * low : 0.04;
    const float peak = max(colour.r, max(colour.g, colour.b));
    if (peak < start) {
        return colour;
    }
    const float d = 1.0 - start;
    const float new_peak = 1.0 - d * d / (peak + d - start);
    colour *= new_peak / peak;
    const float g = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0);
    return mix(colour, vec3(new_peak), g);
}

// Different for neighbouring pixels, but without a visible pattern. By Jorge Jimenez.
float scatter_noise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// From the eye through a point of the picture, both from -1 to 1.
vec3 ray_through(View view, vec2 point) {
    if (view.eye.w < 0.5) {
        return -view.eye.xyz;
    }
    return normalize(view.rays[0].xyz * point.x + view.rays[1].xyz * point.y + view.rays[2].xyz);
}
