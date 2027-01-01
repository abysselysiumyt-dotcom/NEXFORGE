# Material files

A material made of nodes is a UTF-8 text file in JSON that ends with `.nfmaterial`. Studio puts them
into the folder `materials` of the project. Scenes refer to them by ID, see
[project-format.md](project-format.md).

```json
{
  "format": "nexforge-material",
  "version": 1,
  "double_sided": false,
  "nodes": [
    {
      "id": 1,
      "type": "output",
      "place": [0, 0],
      "inputs": {
        "colour": { "node": 2, "output": "rgb" },
        "roughness": 0.8
      }
    },
    {
      "id": 2,
      "type": "picture",
      "place": [-300, 0],
      "use": "colour",
      "picture": "d3b2e655ae588e56f1fd5f8fd04215c1"
    }
  ]
}
```

| Field of a node | Meaning |
| --- | --- |
| `id` | A whole number from 1, different for each node |
| `type` | What it does. All types, with their inputs and outputs, are in `engine/material/src/node_types.cpp` |
| `place` | Where its top left corner is in the editor |
| `inputs` | For each input either its numbers, or the `node` and `output` that it is connected to. What is left out has the usual value |
| `use` | Only for `picture`: `colour`, `numbers`, `normals` (Y up) or `normals_directx` (Y down) |
| `picture` | Only for `picture`: the ID of the file |
| `text`, `size` | Only for `comment`, a frame with a title |

The first node, and only that one, is the `output`. Nodes cannot be connected in a circle. Unknown
fields, types and inputs are errors, because they would be lost on the next save.

Numbers are linear light for colours. `opacity` below 0.5 leaves a hole.

## How numbers fit together

Inputs have from one to four numbers, or take any. One number fits everywhere and is used for all.
What is too long is cut off at the end, and what is too short gets zeros. Only when a node
calculates with two inputs of different lengths, such as two numbers plus three, there is no
sensible answer. Then the node has a problem, which Studio shows.

## Changing the format

The same rules as for [scenes](scene-format.md#changing-the-format). The `key` of a node type or a pin is part of the
format and never changes. Its name in Studio may.
