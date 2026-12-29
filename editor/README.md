# NEXFORGE Studio

The editor. [docs/architecture.md](../docs/architecture.md) describes how it is built.

| Action | How |
| --- | --- |
| Select | Click in the viewport or in the hierarchy |
| Select several | Ctrl + click |
| Select nothing | Click an empty place |
| Play and stop | F5. Stop brings back the scene exactly as it was. |
| Pause, and go on in single steps | F6, F7 |
| Move, rotate, scale | 2, 3, 4, then drag a coloured handle. 1 hides the handles. |
| In steps | Hold Ctrl while dragging: 0.5 m, 15 degrees, 10% |
| Cancel a drag | Escape |
| Follow the object's own axes | The "World axes" button |
| Move the camera | W, A, S, D, and Q and E for down and up. Shift is faster. |
| Look around | Right drag in the viewport. While flying it turns the head, otherwise it circles around a point. |
| Move sideways | Shift + right drag, or middle drag |
| Zoom | Mouse wheel |
| Focus on the selection | F |
| Import a model | Create > Import model, or the button in the Files panel. GLB is best. |
| Use a model of the project again | Drag it from the Files panel into the viewport, or double-click it |
| Add a light | Create > Sun or Lamp. Turn a sun to change where it shines. |
| Change a material | Select a shape: colour, metallic, roughness and glow |
| Make something fall | Select it and set Physics to Moving |
| Create | The Create menu, or the Create button in the hierarchy |
| Change the parent | Drag an entry onto another in the hierarchy |
| Rename, duplicate, delete | F2, Ctrl+D, Del |
| Undo, redo | Ctrl+Z, Ctrl+Y |
| New, open and recent projects | File > Projects |
| Open a scene of the project | Double-click it in the Files panel |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Change a number | Drag it, or double-click it to type |

While a scene is played, it has a green frame and cannot be changed. The camera works.

New shapes and models are Fixed: they are solid, but stay where they are. With None, others
pass through them. A fixed object inside a moving one becomes a part of it, such as the legs
of a table.

A scene without lights gets a neutral light, so that it is not dark. It goes away with the
first light of your own. Materials of models come from their files and cannot be changed yet.

Unsaved changes are copied once per minute. If Studio crashes, it offers them at the next
start.

Settings, recovery copies and the log are in `%APPDATA%\NEXFORGE` on Windows and in `~/.config/NEXFORGE` on
Linux.
