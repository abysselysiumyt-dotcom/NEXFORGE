// What clouds are made of. Include environment.glsl first. Lengths are in km.

const float planet = 6360.0;

// The distance to a height above the ground, looking up from below it. Written so that
// small differences between large numbers do not matter.
float distance_to_height(float from, float to, float up) {
    const float r = planet + from;
    const float b = r * up;
    const float c = (to - from) * (2.0 * planet + from + to);
    const float root = sqrt(max(b * b + c, 0.0));
    return b >= 0.0 ? c / (b + root) : root - b;
}

float between(float value, float low, float high) {
    return clamp((value - low) / (high - low), 0.0, 1.0);
}

// How dense the clouds are. `level` is the place in the layer, from 0 to 1.
float density_at(View view, vec3 place, float level, bool fine) {
    const vec3 moved = place + vec3(view.cloud_picture.x, 0.0, view.cloud_picture.y);
    // Fair weather clouds: flat below, round above, with gaps of blue.
    const float where = textureLod(cloud_noise, vec3(moved.xz / 23.0, 0.37).xzy, 0.0).g;
    const float coverage = clamp(view.clouds.x + (where - 0.55) * 0.75 * (1.0 - view.clouds.x), 0.0, 1.0);
    const float profile = smoothstep(0.0, 0.12, level) * (1.0 - smoothstep(0.30, 1.0, level));
    const vec4 shape = textureLod(cloud_noise, vec3(moved.x, moved.y * 1.2, moved.z) / 5.2, 0.0);
    const float lumps = shape.g * 0.625 + shape.b * 0.25 + shape.a * 0.125;
    const float base = between(shape.r, lumps - 1.0, 1.0) * profile;
    float density = between(base, 1.0 - coverage * 0.86, 1.0);
    if (density <= 0.0 || !fine) {
        return density;
    }
    // The edges are eaten away in small pieces: wispy below and billowy above.
    const vec3 small = textureLod(cloud_noise, moved / 0.83, 0.0).gba;
    const float detail = small.r * 0.55 + small.g * 0.30 + small.b * 0.15;
    const float bite = mix(detail, 1.0 - detail, clamp(level * 6.0, 0.0, 1.0)) * 0.32;
    return between(density, bite, 1.0);
}

// Lost light per km, at full density.
float cloud_strength(View view) { return view.clouds.y * 34.0; }

// How much light in this direction gets through all clouds above a place, which is in metres.
float through_clouds(View view, vec3 position, vec3 to_light) {
    if (to_light.y < 0.02 || view.clouds.y <= 0.0) {
        return 1.0;
    }
    const float bottom = view.clouds.z;
    const float thickness = view.clouds.w;
    const float height = position.y * 0.001;
    const float start = distance_to_height(min(height, bottom), bottom, to_light.y);
    const float end = distance_to_height(min(height, bottom), bottom + thickness, to_light.y);
    const int steps = 6;
    const float size = (end - start) / float(steps);
    float sum = 0.0;
    for (int i = 0; i < steps; ++i) {
        const float t = start + (float(i) + 0.5) * size;
        const float level = (float(i) + 0.5) / float(steps);
        const vec3 place = vec3(position.x * 0.001 + to_light.x * t, bottom + level * thickness,
                                position.z * 0.001 + to_light.z * t);
        sum += density_at(view, place, level, false) * size;
    }
    // Light that is scattered on the way still arrives, so shadows of clouds are not black.
    return mix(exp(-sum * cloud_strength(view) * 0.35), 1.0, 0.12);
}
