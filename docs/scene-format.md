# Scene files

A scene is a UTF-8 text file in JSON with the ending `.nfscene`. Each value is on its own
line, so that Git can show and merge changes.

```json
{
  "format": "nexforge-scene",
  "version": 2,
  "entities": [
    {
      "id": "2b94e7d1c0683f5a8e17b3d62f4ca905",
      "name": "Cube",
      "parent": "7d1f0c5e9a3b4486b2c81e6f05d794a1",
      "position": [-0.9, 0.5, 0],
      "rotation": [0, 0, 0, 1],
      "scale": [1, 1, 1],
      "shape": { "type": "cube", "colour": [0.9, 0.28, 0.05], "metallic": 0, "roughness": 0.6, "glow": 0 }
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
| `shape` | `type` is `cube`, `sphere` or `plane`; `colour` is linear red, green, blue; `metallic` and `roughness` are from 0 to 1; `glow` is how much light of its colour it gives off | No shape |
| `light` | `type` is `directional`, which shines along the entity's -Z axis, or `point`; `colour`; `strength` | No light |
| `model` | The ID of an imported file, see [project-format.md](project-format.md) | No model |

Siblings are ordered as in the file. NEXFORGE writes parents before their children, but
reads any order. Unknown fields are errors, since they would be lost on the next save.

Within `shape` and `light`, only `type` is needed. The others start as white, 0, 0.6, 0 and
a strength of 1.

## Versions

| Version | Since | Change |
| --- | --- | --- |
| 1 | Foundation 0.1, step 3 | |
| 2 | Foundation 0.1, step 7 | `light`, `model`, and `metallic`, `roughness` and `glow` of shapes |

## Changing the format

1. Raise `scene_format_version` when an older NEXFORGE would refuse or misread new files.
2. Keep reading every earlier version.
3. Add a file for the new version to `tests/data/`, and never edit the ones there.
