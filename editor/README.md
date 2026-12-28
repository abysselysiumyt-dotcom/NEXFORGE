# NEXFORGE Studio

The editor. [docs/architecture.md](../docs/architecture.md) describes how it is built.

| Action | How |
| --- | --- |
| Select | Click in the viewport or in the hierarchy |
| Select several | Ctrl + click |
| Select nothing | Click an empty place |
| Move, rotate, scale | 2, 3, 4, then drag a coloured handle. 1 hides the handles. |
| In steps | Hold Ctrl while dragging: 0.5 m, 15 degrees, 10% |
| Cancel a drag | Escape |
| Follow the object's own axes | The "World axes" button |
| Move the camera | W, A, S, D, and Q and E for down and up. Shift is faster. |
| Look around | Right drag in the viewport. While flying it turns the head, otherwise it circles around a point. |
| Move sideways | Shift + right drag, or middle drag |
| Zoom | Mouse wheel |
| Focus on the selection | F |
| Create | The Create menu, or the Create button in the hierarchy |
| Change the parent | Drag an entry onto another in the hierarchy |
| Rename, duplicate, delete | F2, Ctrl+D, Del |
| Undo, redo | Ctrl+Z, Ctrl+Y |
| New, open and recent projects | File > Projects |
| Open a scene of the project | Double-click it in the Files panel |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Change a number | Drag it, or double-click it to type |

Unsaved changes are copied once per minute. If Studio crashes, it offers them at the next
start.

Settings, recovery copies and the log are in `%APPDATA%\NEXFORGE` on Windows and in `~/.config/NEXFORGE` on
Linux.
