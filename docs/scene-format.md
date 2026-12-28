# Scene files

A scene is a UTF-8 text file in JSON with the ending `.nfscene`. Each value is on its own
line, so that Git can show and merge changes.

```json
{
  "format": "nexforge-scene",
  "version": 1,
  "entities": [
    {
      "id": "2b94e7d1c0683f5a8e17b3d62f4ca905",
      "name": "Cube",
      "parent": "7d1f0c5e9a3b4486b2c81e6f05d794a1",
      "position": [-0.9, 0.5, 0],
      "rotation": [0, 0, 0, 1],
      "scale": [1, 1, 1],
      "shape": { "type": "cube", "colour": [0.9, 0.28, 0.05] }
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
| `shape` | `type` is `cube`, `sphere` or `plane`; `colour` is linear red, green, blue | Not visible |

Siblings are ordered as in the file. NEXFORGE writes parents before their children, but
reads any order. Unknown fields are errors, since they would be lost on the next save.

## Changing the format

1. Raise `scene_format_version` when an older NEXFORGE would refuse or misread new files.
2. Keep reading every earlier version.
3. Add a file for the new version to `tests/data/`, and never edit the ones there.
