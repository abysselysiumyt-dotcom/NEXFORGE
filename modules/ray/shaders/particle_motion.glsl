// Works out where a particle is from its age alone, by going through its whole life. Nothing is
// remembered from frame to frame, so any time can be shown at once. Include particle.glsl first.
// bounds_of() in effect_previews.cpp does most of the same on the CPU, for a few particles.

// "PCG3D" by Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020.
vec3 random(uvec3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return vec3(v >> 8u) / 16777216.0;
}

// Seen from the emitter, without its size.
struct Particle {
    uvec3 name;
    vec3 place;
    vec3 velocity;
    vec3 colour;
    float opacity;
    float size;
    float angle; // In radians.
    float life;
    float age;
    bool dead;
};

float variable(Emitter e, Particle p, float time, uint number) {
    switch (number) {
    case 0u: return p.age;
    case 1u: return clamp(p.age / max(p.life, 1e-4), 0.0, 1.0);
    case 2u: return p.life;
    case 3u: return time;
    case 4u: return random(p.name + uvec3(0u, 0u, 15485863u)).x;
    case 5u: return random(p.name + uvec3(0u, 0u, 15485863u)).y;
    case 6u: return random(p.name + uvec3(0u, 0u, 15485863u)).z;
    case 7u: return float(p.name.x & 0xFFFFFFu);
    case 8u: return p.place.x;
    case 9u: return p.place.y;
    case 10u: return p.place.z;
    case 11u: return p.velocity.x;
    case 12u: return p.velocity.y;
    case 13u: return p.velocity.z;
    case 14u: return length(p.velocity);
    default: return p.size;
    }
}

// A calculator with a stack. In the order of FormulaStep::Op.
vec3 formula(Emitter e, Particle p, float time, uint first, uint count) {
    float stack[16];
    for (int i = 0; i < 16; ++i) {
        stack[i] = 0.0;
    }
    int top = 2; // Of the values on it. The lowest ones are never used.
    vec3 result = vec3(0.0);
    for (uint i = 0u; i < count && top < 15 && top >= 2; ++i) {
        const vec4 instruction = particle_data[first + i];
        const float a = stack[top];
        const float b = stack[top - 1];
        const float c = stack[top - 2];
        switch (uint(instruction.x)) {
        case 0u: stack[++top] = instruction.y; break;
        case 1u: stack[++top] = variable(e, p, time, uint(instruction.y)); break;
        case 2u: stack[--top] = b + a; break;
        case 3u: stack[--top] = b - a; break;
        case 4u: stack[--top] = b * a; break;
        case 5u: stack[--top] = a == 0.0 ? 0.0 : b / a; break;
        case 6u: stack[--top] = pow(max(abs(b), 1e-20), a); break;
        case 7u: stack[--top] = a == 0.0 ? 0.0 : b - a * floor(b / a); break;
        case 8u: stack[top] = -a; break;
        case 9u: stack[--top] = b < a ? 1.0 : 0.0; break;
        case 10u: stack[--top] = b > a ? 1.0 : 0.0; break;
        case 11u: stack[top] = sin(a); break;
        case 12u: stack[top] = cos(a); break;
        case 13u: stack[top] = abs(a); break;
        case 14u: stack[top] = sqrt(max(a, 0.0)); break;
        case 15u: stack[top] = floor(a); break;
        case 16u: stack[top] = a - floor(a); break;
        case 17u: stack[top] = exp(min(a, 60.0)); break;
        case 18u: stack[top] = sign(a); break;
        case 19u: stack[--top] = min(b, a); break;
        case 20u: stack[--top] = max(b, a); break;
        case 21u: stack[--top] = a >= b ? 1.0 : 0.0; break;
        case 22u: top -= 2; stack[top] = min(max(c, b), a); break;
        case 23u: top -= 2; stack[top] = c + (b - c) * a; break;
        case 24u: {
            const float wide = b - c;
            const float t = clamp(wide == 0.0 ? 0.0 : (a - c) / wide, 0.0, 1.0);
            top -= 2;
            stack[top] = t * t * (3.0 - 2.0 * t);
            break;
        }
        default: {
            --top;
            const float value = isnan(a) || isinf(a) ? 0.0 : clamp(a, -1e6, 1e6);
            const uint part = uint(instruction.y);
            result = vec3(part == 0u ? value : result.x, part <= 1u ? value : result.y, value);
            break;
        }
        }
    }
    return result;
}

const uint operation_size = 13u;

// Compilers put a copy of a function wherever it is called, and value_of() is large. So everything
// below calls it as rarely as possible, and particles.comp has only one place for each of the
// functions below. Before, a software renderer needed over half a minute to prepare the shader.

// The value of an input of the operation that begins at `at`.
vec3 value_of(Emitter e, Particle p, float time, uint at, uint input_index) {
    const uint place = at + 1u + input_index * 3u;
    const vec4 head = particle_data[place];
    const vec3 a = particle_data[place + 1u].xyz;
    switch (uint(head.x)) {
    case 0u:
        return a;
    case 1u: {
        const uint key = uint(particle_data[at].z) * 4u + input_index + 1u;
        const vec3 r = random(p.name + uvec3(0u, 0u, 7919u * key));
        return mix(a, particle_data[place + 2u].xyz, head.w > 0.5 ? r.xxx : r);
    }
    case 2u: {
        const float samples = head.z - 1.0;
        const float where = clamp(p.age / max(p.life, 1e-4), 0.0, 1.0) * samples;
        const float low = min(floor(where), samples - 1.0);
        const uint first = uint(head.y) + uint(low);
        return mix(particle_data[first].xyz, particle_data[first + 1u].xyz, where - low);
    }
    default:
        return formula(e, p, time, uint(head.y), uint(head.z));
    }
}

// Noise and its slope. After Inigo Quilez, "Value noise derivatives".
vec3 noise_slope(vec3 p, uint seed) {
    const vec3 cell = floor(p);
    const vec3 f = p - cell;
    const vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const vec3 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    const uvec3 c = uvec3(ivec3(cell));
    float v[8];
    for (uint i = 0u; i < 8u; ++i) {
        v[i] = random(c + uvec3(i & 1u, (i >> 1u) & 1u, i >> 2u) + uvec3(0u, 0u, seed)).x;
    }
    const float k1 = v[1] - v[0];
    const float k2 = v[2] - v[0];
    const float k3 = v[4] - v[0];
    const float k4 = v[0] - v[1] - v[2] + v[3];
    const float k5 = v[0] - v[2] - v[4] + v[6];
    const float k6 = v[0] - v[1] - v[4] + v[5];
    const float k7 = -v[0] + v[1] + v[2] - v[3] + v[4] - v[5] - v[6] + v[7];
    return du * vec3(k1 + k4 * u.y + k6 * u.z + k7 * u.y * u.z,
                     k2 + k5 * u.z + k4 * u.x + k7 * u.z * u.x,
                     k3 + k6 * u.x + k5 * u.y + k7 * u.x * u.y);
}

// Swirls that never gather in one place, since the two slopes are at a right angle to it.
vec3 curl_noise(vec3 p) {
    return clamp(cross(noise_slope(p, 101u), noise_slope(p + 31.7, 709u)), -3.0, 3.0);
}

// The emitter's directions in the world without its size, and its size.
struct Frame {
    vec3 origin;
    mat3 turn;
    vec3 lengths;
    float scale;
};
Frame frame_of(Emitter e) {
    const vec3 lengths = vec3(length(e.world[0].xyz), length(e.world[1].xyz), length(e.world[2].xyz));
    return Frame(e.world[3].xyz,
                 mat3(e.world[0].xyz / max(lengths.x, 1e-6), e.world[1].xyz / max(lengths.y, 1e-6),
                      e.world[2].xyz / max(lengths.z, 1e-6)),
                 lengths, max((lengths.x + lengths.y + lengths.z) / 3.0, 1e-6));
}

// Evenly to all sides.
vec3 any_direction(vec2 r) {
    const float height = 1.0 - 2.0 * r.x;
    const float wide = sqrt(max(1.0 - height * height, 0.0));
    const float around = r.y * 6.2831853;
    return vec3(cos(around) * wide, height, sin(around) * wide);
}

Particle born(Emitter e, Frame frame, uvec3 name, float time) {
    Particle p = Particle(name, vec3(0.0), vec3(0.0), vec3(1.0), 1.0, 0.1, 0.0, 1.0, 0.0, false);
    // Places are in the emitter's own size, which can be uneven.
    const vec3 stretch = frame.lengths / frame.scale;
    uint at = e.program.x;
    for (uint i = 0u; i < e.program.y; ++i, at += operation_size) {
        const vec4 head = particle_data[at];
        const vec3 a = value_of(e, p, time, at, 0u);
        if (uint(head.x) == 0u) { // The other inputs may depend on how long it lives.
            p.life = clamp(a.x, 1e-3, e.clock.y);
        }
        const vec3 b = value_of(e, p, time, at, 1u);
        const uint key = uint(head.z);
        const vec3 r = random(name + uvec3(0u, 0u, 104729u * (key + 1u)));
        const vec3 r2 = random(name + uvec3(0u, 0u, 1299709u * (key + 1u)));
        switch (uint(head.x)) {
        case 0u:
            p.size = b.x;
            p.colour = value_of(e, p, time, at, 2u);
            p.opacity = value_of(e, p, time, at, 3u).x;
            break;
        case 1u:
            p.place += (r - 0.5) * a * stretch;
            break;
        case 2u:
            p.place += any_direction(r.xy) * a.x * (head.y > 0.5 ? 1.0 : pow(r.z, 1.0 / 3.0)) * stretch;
            break;
        case 3u: {
            const float around = r.x * 6.2831853;
            const vec3 out_of = vec3(cos(around), 0.0, sin(around));
            const float turn = r.y * 6.2831853;
            const float thick = b.x * 0.5 * sqrt(r.z);
            p.place += (out_of * (a.x + cos(turn) * thick) + vec3(0.0, sin(turn) * thick, 0.0)) * stretch;
            break;
        }
        case 4u: {
            const float around = r.x * 6.2831853;
            const float wide = a.x * (head.y > 0.5 ? 1.0 : sqrt(r.y));
            const float height = b.x;
            p.place += vec3(cos(around) * wide, (r.z - 0.5) * height, sin(around) * wide) * stretch;
            break;
        }
        case 5u:
            p.velocity += a;
            break;
        case 6u: {
            // Within a cone around the emitter's own Y axis, evenly.
            const float height = mix(1.0, cos(radians(b.x)), r.x);
            const float around = r.y * 6.2831853;
            const float wide = sqrt(max(1.0 - height * height, 0.0));
            p.velocity += vec3(cos(around) * wide, height, sin(around) * wide) * a.x;
            break;
        }
        case 7u: {
            const vec3 away = p.place - b;
            const float far = length(away);
            p.velocity += (far > 1e-4 ? away / far : any_direction(r2.xy)) * a.x;
            break;
        }
        default:
            p.angle += radians(a.x);
            break;
        }
    }
    return p;
}

// What pushes it right now.
struct Push {
    vec3 force;
    float drag;
    float limit;
};
Push push_on(Emitter e, Frame frame, Particle p, float time) {
    Push push = Push(vec3(0.0), 0.0, 1e9);
    uint at = e.program.x + e.program.y * operation_size;
    for (uint i = 0u; i < e.program.z; ++i, at += operation_size) {
        const vec3 a = value_of(e, p, time, at, 0u);
        const vec3 b = value_of(e, p, time, at, 1u);
        const vec3 c = value_of(e, p, time, at, 2u);
        switch (uint(particle_data[at].x)) {
        case 9u:
            push.force -= vec3(frame.turn[0].y, frame.turn[1].y, frame.turn[2].y) * a.x;
            break;
        case 10u:
            push.force += a;
            break;
        case 11u:
            push.drag += a.x;
            break;
        case 12u: {
            const float size = max(b.x, 1e-3);
            const float change = c.x * time;
            push.force += curl_noise(p.place / size + vec3(0.0, change, change * 0.37) +
                                     vec3(float(e.sizes.y & 255u) * 1.31)) * a.x;
            break;
        }
        case 13u: {
            const float far = length(p.place.xz);
            const vec3 away = far > 1e-4 ? vec3(p.place.x / far, 0.0, p.place.z / far) : vec3(0.0);
            push.force += vec3(away.z, 0.0, -away.x) * a.x - away * b.x;
            break;
        }
        case 14u: {
            const vec3 to = c - p.place;
            const float far = length(to);
            const float radius = b.x;
            const float part = radius > 0.0 ? clamp(1.0 - far / radius, 0.0, 1.0) : 1.0;
            // Close to it, the pull gets weak. Or else they would shoot past it forever.
            push.force += to / max(far, 0.25) * a.x * part;
            break;
        }
        case 15u: {
            const float strength = b.x;
            push.force += a * strength;
            push.drag += strength;
            break;
        }
        case 16u:
            push.limit = min(push.limit, max(a.x, 0.0));
            break;
        default:
            break; // Collisions come after the step.
        }
    }
    return push;
}

// Moves on under an even push. The air slows it down: v' = g - k v has these solutions.
void move(inout Particle p, Push push, float seconds) {
    p.velocity *= min(push.limit / max(length(p.velocity), 1e-6), 1.0);
    const float k = push.drag;
    const float left = exp(-k * seconds);
    const float reach = k > 1e-3 ? (1.0 - left) / k : seconds;
    const float fall = k > 1e-3 ? (seconds - reach) / k : 0.5 * seconds * seconds;
    p.place += p.velocity * reach + push.force * fall;
    p.velocity = p.velocity * left + push.force * reach;
    const float speed = length(p.velocity);
    if (speed > push.limit) {
        p.velocity *= push.limit / speed;
    }
    p.age += seconds;
}

void collide(Emitter e, Frame frame, inout Particle p, float time) {
    uint at = e.program.x + e.program.y * operation_size;
    for (uint i = 0u; i < e.program.z; ++i, at += operation_size) {
        const vec4 head = particle_data[at];
        const uint op = uint(head.x);
        if (op != 17u && op != 18u) {
            continue;
        }
        const vec3 a = value_of(e, p, time, at, 0u);
        if (op == 17u) {
            // Up in the world, seen from the emitter.
            const vec3 up = vec3(frame.turn[0].y, frame.turn[1].y, frame.turn[2].y);
            const float ground = (a.x - frame.origin.y) / frame.scale;
            const float above = dot(up, p.place) - ground - p.size * 0.5;
            if (above >= 0.0) {
                continue;
            }
            p.place -= up * above;
            const float into = dot(p.velocity, up);
            if (head.y > 1.5) {
                p.dead = true;
            } else if (into >= 0.0) {
                continue; // It is on its way up, such as smoke that begins on the ground.
            } else if (head.y > 0.5) {
                p.velocity = vec3(0.0);
            } else {
                const float friction = clamp(value_of(e, p, time, at, 2u).x, 0.0, 1.0);
                // Very slow ones come to rest.
                const float bounce = into > -0.3 ? 0.0 : clamp(value_of(e, p, time, at, 1u).x, 0.0, 1.0);
                p.velocity = (p.velocity - up * into) * (1.0 - friction) - up * into * bounce;
            }
        } else {
            const vec3 half_size = a * 0.5;
            const bool inside = all(lessThanEqual(abs(p.place), half_size));
            p.dead = p.dead || (inside == (head.y > 0.5));
        }
    }
}

// What depends only on the moment. Also used for earlier moments, for trails.
void finish(Emitter e, inout Particle p, float time) {
    uint at = e.program.x + (e.program.y + e.program.z) * operation_size;
    for (uint i = 0u; i < e.program.w; ++i, at += operation_size) {
        const vec4 head = particle_data[at];
        const vec3 a = value_of(e, p, time, at, 0u);
        const vec3 b = value_of(e, p, time, at, 1u);
        const uint key = uint(head.z);
        switch (uint(head.x)) {
        case 19u: {
            // Each one wobbles in its own way, and ends where it would have been on average.
            const vec3 often = 1.5 + 3.0 * random(p.name + uvec3(0u, 0u, 104729u * (key + 1u)));
            const vec3 phase = random(p.name + uvec3(0u, 0u, 1299709u * (key + 1u))) * 6.2831853;
            p.place += a.x * (sin(p.age * often + phase) - sin(phase)) / often;
            p.velocity += a.x * cos(p.age * often + phase);
            break;
        }
        case 20u: {
            const float speed = radians(a.x);
            const float turned = speed * p.age;
            const mat2 circle = mat2(cos(turned), sin(turned), -sin(turned), cos(turned));
            p.place.xz = circle * p.place.xz;
            p.velocity.xz = circle * p.velocity.xz + speed * vec2(-p.place.z, p.place.x);
            break;
        }
        case 21u:
            p.size *= a.x;
            break;
        case 22u:
            p.colour *= a;
            break;
        case 23u:
            p.opacity *= a.x;
            break;
        case 24u:
            p.angle += radians(a.x) * p.age;
            break;
        case 25u:
        case 26u: {
            const float low = value_of(e, p, time, at, 2u).x;
            const float high = value_of(e, p, time, at, 3u).x;
            const float part = clamp((length(p.velocity) - low) / max(high - low, 1e-4), 0.0, 1.0);
            const vec3 factor = mix(a, b, part);
            if (uint(head.x) == 25u) {
                p.colour *= factor;
            } else {
                p.size *= factor.x;
            }
            break;
        }
        case 27u: {
            const float often = b.x;
            const vec3 r = random(p.name + uvec3(0u, 0u, 104729u * (key + 1u)));
            const float t = p.age * often + r.x * 64.0;
            const vec3 now = random(uvec3(uint(t), p.name.x, key));
            const vec3 next = random(uvec3(uint(t) + 1u, p.name.x, key));
            p.opacity *= 1.0 - a.x * mix(now.x, next.x, smoothstep(0.0, 1.0, fract(t)));
            break;
        }
        default:
            switch (uint(head.y)) {
            case 0u: p.place = a; break;
            case 1u: p.place += a; break;
            case 2u: p.velocity = a; break;
            case 3u: p.size = a.x; break;
            case 4u: p.colour = a; break;
            case 5u: p.opacity = a.x; break;
            default: p.angle = radians(a.x); break;
            }
            break;
        }
    }
}

// How it is when it is `age` seconds old, or when it dies before that. `time` is that of the emitter
// when it was born. Takes `p` along in whole steps only, so that its way does not depend on which
// moments one asks for.
Particle live(Emitter e, Frame frame, inout Particle p, float age, float time) {
    const float end = min(age, p.life);
    Particle now = p;
    for (uint i = 0u; i < 1000u; ++i) {
        if (now.dead || now.age >= end) {
            break;
        }
        const bool whole = i < e.sizes.x && now.age + e.clock.x <= end;
        const Push push = push_on(e, frame, now, time + now.age);
        move(now, push, whole ? e.clock.x : end - now.age);
        collide(e, frame, now, time + now.age);
        if (!whole) {
            break;
        }
        p = now;
    }
    return now;
}

vec3 in_world(Frame frame, vec3 place) { return frame.origin + frame.turn * place * frame.scale; }
