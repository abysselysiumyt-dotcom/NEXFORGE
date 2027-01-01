# Scene files

A scene is a UTF-8 text file in JSON with the ending `.nfscene`. Each value is on its own
line, so that Git can show and merge changes.

```json
{
  "format": "nexforge-scene",
  "version": 8,
  "timeline": { "length": 5, "loop": true },
  "entities": [
    {
      "id": "2b94e7d1c0683f5a8e17b3d62f4ca905",
      "name": "Cube",
      "parent": "7d1f0c5e9a3b4486b2c81e6f05d794a1",
      "position": [-0.9, 0.5, 0],
      "rotation": [0, 0, 0, 1],
      "scale": [1, 1, 1],
      "shape": { "type": "cube", "colour": [0.9, 0.28, 0.05], "metallic": 0, "roughness": 0.6, "glow": 0 },
      "body": { "type": "moving", "mass": 1, "friction": 0.5, "bounce": 0 },
      "animation": {
        "position": [
          { "time": 0, "value": [-0.9, 0.5, 0], "easing": "smooth" },
          { "time": 2, "value": [-0.9, 3, 0], "easing": "smooth" }
        ]
      }
    }
  ]
}
```

| Field | Meaning | If left out |
| --- | --- | --- |
| `id` | 32 hexadecimal digits, not all zero, unique in the file | Error |
| `name` | Any text. Names may repeat. | Error |
| `parent` | The `id` of another entity in this file | Top level |
| `position` | X, Y, Z in metres, relative to the parent | `[0, 0, 0]` |
| `rotation` | Quaternion X, Y, Z, W of length 1 | `[0, 0, 0, 1]` |
| `scale` | X, Y, Z factors. Negative ones mirror. | `[1, 1, 1]` |
| `shape` | `type` is `cube`, `sphere`, `plane` or `mesh`; `colour` is linear red, green, blue; `metallic` and `roughness` are from 0 to 1; `glow` is how much light of its colour it gives off | No shape |
| `light` | `type` is `directional`, which shines along the entity's -Z axis, `moon`, which does the same, or `point`; `colour`; `strength`; `shadows` is `true` or `false` | No light |
| `sky` | Air around the world. `brightness` of the sky and `stars`, both usually 1. The first `directional` light is its sun, the first `moon` its moon | No sky |
| `clouds` | `coverage` from 0 to 1; `density`, usually 1; `height` and `thickness` in metres; `wind` in metres per second; `wind_direction` in degrees, where 0 is -Z and 90 is +X; `shadows` on the ground from 0 to 1. Needs a `sky` in the scene | No clouds |
| `fog` | `colour`; `density` per metre at a height of 0; `height` in metres at which about a third is left | No fog |
| `particles` | A particle emitter, see below | No particles |
| `effect` | ID of an effect that is a file, see below | No effect |
| `water` | A pool, a lake or the sea, see below. Its `scale` is the size in metres, and Y the depth | No water |
| `bone` | `length` in metres. Part of a skeleton, along the entity's +Y axis | No bone |
| `skin` | Which bones bend the shape or model, see below | Not bent |
| `body` | `type` is `fixed` or `moving`; `mass` in kg; `friction` and `bounce` from 0 to 1 | Not solid |
| `animation` | Lists of keys for `position`, `rotation` and `scale`, in the order of their times. Until the next key, `easing` is `smooth`, `linear` or `hold`. | Not animated |
| `model` | The ID of an imported file, see [project-format.md](project-format.md) | No model |
| `material` | Only with a `model`: the ID of a [material](material-format.md) that replaces all of its own | Those of the model |

`timeline` is the length in seconds, from 0.1 to 3600, and whether it repeats. Without it, it
is 5 seconds and repeats. `position`, `rotation` and `scale` of an animated entity are its
place at time 0.

Siblings are ordered as in the file. NEXFORGE writes parents before their children, but
reads any order. Unknown fields are errors, since they would be lost on the next save.

Within `shape`, `light` and `body`, only `type` is needed. The others start as white, 0, 0.6, 0,
a strength of 1, shadows, a mass of 1, a friction of 0.5 and a bounce of 0. No field of `sky`,
`clouds` and `fog` is needed.

The `material` of a shape is the ID of a [material made of nodes](material-format.md). Of the other
fields, only `colour` counts then, and only if the material uses it.

A shape of type `mesh` has a `mesh` with `points`, each of three numbers in metres, and `faces`,
each a list of three or more numbers of points, counted from 0 and counter-clockwise as seen from
outside. `smooth` makes edges look round unless they are sharper than about 50 degrees. `rounding`
from 0 to 4 is how often the shape is made rounder and finer (Catmull-Clark) when it is drawn.

## Skin

```json
"skin": {
  "bend": true,
  "bones": [
    { "id": "7d1f0c5e9a3b4486b2c81e6f05d794a1", "rest": [1, 0, 0, 0, 0, 1, 0, 0.5, 0, 0, 1, 0] }
  ],
  "weights": [
    [0, 1], [0, 0.25], []
  ]
}
```

`id` is an entity of this scene with a `bone`. `rest` is the upper three rows of the matrix from the
bone to this entity where the bone changes nothing. `weights` has one list for each point of the
`mesh`, or for each vertex of the model, part after part: pairs of a bone, counted from 0, and how
strongly the point follows it. There are four pairs at most, and their sum is 1 at most. What is
missing stays with the entity itself. With another number of points, all are ignored. `bend` is
`false` while the skeleton is being changed.

## Particles

An emitter is a list of modules. [nex-particles.md](nex-particles.md) lists them with their inputs.

```json
"particles": {
  "modules": [
    { "type": "spawn_rate", "rate": 40 },
    { "type": "initialize", "lifetime": { "random": [1, 2] }, "colour": [1, 0.4, 0.1] },
    { "type": "size_over_life", "scale": { "curve": [[0, 1], [1, 0]], "smooth": true } },
    { "type": "set", "choice": "move_by", "value": { "formula": "sin(age * 5), 0, 0" } },
    { "type": "sprite", "choice": "picture", "picture": "d3b2e655ae588e56f1fd5f8fd04215c1" }
  ]
}
```

| Field | Meaning | If left out |
| --- | --- | --- |
| `enabled` | Of the emitter, or of a module | `true` |
| `type` | The kind of module | It is needed |
| `choice` | What the module is set to, in small letters with `_` instead of spaces | The first one |
| `picture` | Of `sprite`: ID of the picture. See [project-format.md](project-format.md) | Drawn like `glow` |
| `source` | Of `spawn_from_other`: name of the other emitter | Nothing appears |
| All others | Inputs | Their usual value |

An input is a number, or a list of three for places and colours. Or it is an object with one of
`random` (two values), `curve` (points of a time from 0 to 1 and a value, and `smooth`) or `formula`.

`effect` is the ID of an `.nfeffect` file that is shown there.

### Before version 13

An emitter had a fixed set of settings. They are turned into modules when a file is read.
`type` was `glow`, `smoke`, `flame`, `spark`, `drop` or `picture`, and the only field that was needed.

| Field | Meaning | If left out |
| --- | --- | --- |
| `enabled` | Whether it makes particles at all | `true` |
| `picture` | ID of the picture for the type `picture`. See [project-format.md](project-format.md) | Drawn like `glow` |
| `columns`, `rows` | How many drawings the picture has side by side and below each other. Each particle shows them in turn during its life, from the top left | 1 |
| `rate`, `burst` | New ones per second, and how many at once in the beginning | 40, 0 |
| `duration`, `delay`, `repeat` | When it ends, or begins again if `repeat` is `true` | 2, 0, `true` |
| `lifetime` | In seconds | 1.5 |
| `area` | Size of the box in which they begin, in metres | `[0.2, 0.2, 0.2]` |
| `speed`, `angle` | Along +Y, within a cone of so many degrees to each side | 1, 20 |
| `gravity`, `drag`, `turbulence`, `orbit` | Metres per second squared, per second, metres per second, degrees per second | 0 |
| `ground` | They land at a height of 0 | `false` |
| `spin` | Degrees per second around its own middle | 0 |
| `size_start`, `size_end`, `stretch` | In metres, and in seconds of their way | 0.15, 0.05, 0 |
| `colour_start`, `colour_middle`, `colour_end` | Linear light | Orange |
| `opacity`, `glow`, `additive` | `additive` is 0 for smoke, which covers, and 1 for light | 1 |
| `lifetime_spread`, `speed_spread`, `size_spread` | How much they differ, from 0 to 1 | 0.3 |

## Water

The surface is where the entity is. It is always level, whatever the entity's rotation around X and Z.
No field is needed.

| Field | Meaning | If left out |
| --- | --- | --- |
| `endless` | Reaches the horizon on all sides, and has no bottom | `false` |
| `wave_height`, `wave_length` | In metres. 0 to 30, and 0.1 to 1000 | 0.3, 8 |
| `wave_direction` | In degrees, where 0 is -Z and 90 is +X | 30 |
| `wave_speed` | 1 is as in nature | 1 |
| `colour` | Of deep water, as linear light | Dark blue |
| `clarity` | After so many metres, about a third of the light is left | 5 |
| `foam` | From 0 to 1 | 0.5 |
| `ripples` | Whether things that move in it make ripples while the scene is played | `true` |
| `density` | In kg per cubic metre. What is lighter floats | 1000 |

## Versions

| Version | Since | Change |
| --- | --- | --- |
| 1 | Foundation 0.1, step 3 | |
| 2 | Foundation 0.1, step 7 | `light`, `model`, and `metallic`, `roughness` and `glow` of shapes |
| 3 | Foundation 0.1, step 8 | `body` |
| 4 | Foundation 0.1, step 9 | `timeline`, `animation` |
| 5 | Foundation 0.1, step 10 | `sky`, `clouds`, `fog`, lights of type `moon`, `shadows` of lights. Lights in older files throw shadows |
| 6 | Foundation 0.1, step 10 | `shadows` of `clouds` |
| 7 | Foundation 0.1, step 11 | Shapes of type `mesh` with `mesh`, `smooth` and `rounding` |
| 8 | Foundation 0.1, step 12 | `particles` |
| 9 | Foundation 0.1, step 12 | `enabled`, `picture`, `columns`, `rows` and `spin` of `particles`, and their type `picture` |
| 10 | Foundation 0.1, step 12 | `material` of shapes and models |
| 11 | Foundation 0.1, step 12 | `bone`, `skin` |
| 12 | Foundation 0.1, step 12 | `water` |
| 13 | Foundation 0.1, step 12 | `modules` of `particles`, `effect` |

## Effects

An `.nfeffect` file is a scene in the same format with exactly one entity at the top and at least one
with `particles`. A scene refers to it with `effect`, so that all scenes follow when it changes. A
file can use other effects itself.

## Changing the format

1. Raise `scene_format_version` when an older NEXFORGE would refuse or misread new files.
2. Keep reading every earlier version.
3. Add a file for the new version to `tests/data/`, and never edit the ones there.
