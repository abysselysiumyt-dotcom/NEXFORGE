# Nex particles

An effect, such as a fire, consists of emitters. Each emitter is a list of modules, and each module
does one thing: let particles appear, push them, change their colour, draw them. The idea is that of
Niagara in Unreal Engine. [editor/README.md](../editor/README.md) says how to work with them in Studio.

Modules run from top to bottom in four groups:

| Group | When |
| --- | --- |
| Emitter update | Decides how many particles appear, and when |
| Particle spawn | Once for each particle, when it appears |
| Particle update | For as long as it lives |
| Render | Draws it. An emitter can have both renderers |

Forces act first, then what depends on the age, such as "Scale size", whatever their order among each
other is. Modules of the same kind add up, and "Scale ..." modules are multiplied.

## Modules

An input can be one value, a random one between two values, a curve over the life of the particle, or
a formula. Those with a \* are always one value. Each module can be in an emitter several times,
except "Emitter state", "Spawn rate", "Spawn from other", "Initialize particle" and the renderers.

### Emitter update

| Module | In files | What it does | Inputs |
| --- | --- | --- | --- |
| Emitter state | `emitter_state` | How long it runs, and whether it begins again. Choices: Forever, Once | Duration `duration`\*, Delay `delay`\* |
| Spawn rate | `spawn_rate` | New particles all the time | Per second `rate`\* |
| Spawn burst | `spawn_burst` | Many at once, as in an explosion | How many `count`\*, When `time`\* |
| Spawn from other | `spawn_from_other` | Where particles of another emitter die, or along their way. For fireworks. Choices: When it dies, Along its way | How many `count`\*, Keep speed `speed`\* |

### Particle spawn

| Module | In files | What it does | Inputs |
| --- | --- | --- | --- |
| Initialize particle | `initialize` | Life, size, colour and opacity | Lifetime `lifetime`, Size `size`, Colour `colour`, Opacity `opacity` |
| Box location | `box_location` | They begin in a box | Size `size` |
| Sphere location | `sphere_location` | They begin in or on a ball. Choices: Inside, Surface | Radius `radius` |
| Ring location | `ring_location` | They begin in a ring | Radius `radius`, Thickness `thickness` |
| Cylinder location | `cylinder_location` | They begin in or on a cylinder. Choices: Inside, Surface | Radius `radius`, Height `height` |
| Add velocity | `add_velocity` | They fly in a direction | Speed `velocity` |
| Velocity in a cone | `cone_velocity` | They fly within a cone, or to all sides | Speed `speed`, Cone `angle` |
| Velocity from a point | `point_velocity` | They fly away from a point | Speed `speed`, Point `point` |
| Initial rotation | `initial_rotation` | How they are turned when they appear | Angle `angle` |

### Particle update

| Module | In files | What it does | Inputs |
| --- | --- | --- | --- |
| Gravity force | `gravity` | Pulls them down | Strength `strength` |
| Acceleration force | `acceleration` | Pushes them in a direction | Force `acceleration` |
| Drag | `drag` | The air slows them down | Drag `drag` |
| Curl noise force | `curl_noise` | Swirls them around like smoke in the air | Strength `strength`, Swirl size `size`\*, Change `speed`\* |
| Vortex force | `vortex` | Like a whirlwind | Strength `strength`, Pull `pull` |
| Point attraction force | `point_attraction` | Pulls them to a point | Strength `strength`, Radius `radius`\*, Point `point` |
| Wind force | `wind` | Takes them along | Wind `velocity`, Strength `strength` |
| Speed limit | `speed_limit` | They do not get too fast | At most `speed` |
| Collision with the ground | `collision` | They bounce, stick or vanish at a height. Choices: Bounce, Stick, Vanish | Ground `height`\*, Bounce `bounce`, Friction `friction` |
| Kill particles in a box | `kill_volume` | They vanish when they leave a box, or get into it. Choices: Outside, Inside | Box `size` |
| Wobble | `wobble` | Each one sways in its own way | Strength `strength` |
| Orbit | `orbit` | Turns everything around the emitter | Speed `speed` |
| Scale size | `size_over_life` | Grows or shrinks | Scale `scale` |
| Scale colour | `colour_over_life` | Changes its colour | Colour `colour` |
| Scale opacity | `opacity_over_life` | Appears and vanishes softly | Scale `scale` |
| Sprite rotation rate | `spin` | Turns around its middle | Speed `speed` |
| Scale colour by speed | `colour_by_speed` | Another colour for fast ones | Slow `slow`, Fast `fast`, Slow is `low`\*, Fast is `high`\* |
| Scale size by speed | `size_by_speed` | Another size for fast ones | Slow `slow`, Fast `fast`, Slow is `low`\*, Fast is `high`\* |
| Flicker | `flicker` | Gets darker and brighter | Amount `amount`, Speed `speed` |
| Set parameter | `set` | Sets its place, speed, size or colour, for example with a formula. Choices: Position, Move by, Velocity, Size, Colour, Opacity, Angle | Value `value` |

### Render

| Module | In files | What it does | Inputs |
| --- | --- | --- | --- |
| Sprite renderer | `sprite` | Shows each one as a small picture. Choices: Glow, Smoke, Flame, Spark, Drop, Picture | Glow `glow`\*, Add light `additive`\*, Stretch `stretch`\*, Columns `columns`\*, Rows `rows`\* |
| Trail renderer | `trail` | Each one draws a line behind itself | Length `length`\*, Width `width`\*, Glow `glow`\*, Add light `additive`\* |

Curves say nothing useful in "Particle spawn", because the particle is new then.

"Spawn from other" finds the other emitter of the same effect by its name. That one cannot follow
another one itself.

## Formulas

A formula calculates a value for each particle, for example `1 + sin(age * 6) * 0.5`. Places, speeds
and colours have three parts with commas in between, such as `cos(age), 0, sin(age)`. One part alone
counts for all three. There are `+ - * / % ^ < >`, brackets, `pi`, and these names:

| Name | Meaning |
| --- | --- |
| `age` | Seconds since the particle appeared |
| `life` | The same from 0 (new) to 1 (gone) |
| `lifetime` | How many seconds it lives |
| `time` | Seconds since the emitter began |
| `random` | From 0 to 1, different for each particle |
| `random2` | Another one |
| `random3` | And another |
| `index` | The number of the particle: 0, 1, 2 ... |
| `x` | Where it is, seen from the emitter |
| `y` | The same upwards |
| `z` | The same to the front |
| `vx` | How fast it is along X |
| `vy` | How fast it is upwards |
| `vz` | How fast it is along Z |
| `speed` | How fast it is in any direction |
| `size` | Its size in metres |

| Name | Meaning |
| --- | --- |
| `sin` | sin(x), with x in radians |
| `cos` | cos(x) |
| `abs` | abs(x): without its sign |
| `sqrt` | sqrt(x): square root |
| `floor` | floor(x): rounded down |
| `fract` | fract(x): what is after the point |
| `exp` | exp(x) |
| `sign` | sign(x): -1, 0 or 1 |
| `min` | min(a, b) |
| `max` | max(a, b) |
| `step` | step(edge, x): 0 below the edge, 1 above |
| `clamp` | clamp(x, low, high) |
| `mix` | mix(a, b, part): from a to b |
| `smoothstep` | smoothstep(low, high, x): softly from 0 to 1 |

What has no result, such as a division by zero, is 0. Results stay between -1,000,000 and 1,000,000.

## Limits

- An emitter can have 48 modules, and a curve 32 points.
- Particles only collide with a level ground at a height, and not with objects.
- If an emitter moves, its particles move along, see ADR-0049.
- Emitters are drawn from far to near, but the particles within one are not sorted.
- Effects can contain other effects, up to four deep.
