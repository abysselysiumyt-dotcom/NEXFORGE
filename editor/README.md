# NEXFORGE Studio

The editor. [docs/architecture.md](../docs/architecture.md) describes how it is built.

The tabs at the top are for different kinds of work. Each has its own panels, which stay where you
put them.

| Tab | For |
| --- | --- |
| Scene | Building the world. The files of the project are at the bottom |
| Modeling | Changing a shape. Starts right away if one is selected |
| Animation | The timeline, with more space |
| Effects | Fire, explosions, rain and more with Nex particles |
| Game | Seeing and playing it without the tools |

The corner of the viewport shows the frames per second and what the processor and the graphics card
need for one. "Resting" means that nothing moves, so that few pictures are drawn. View > Speed in
the viewport hides it.

| Action | How |
| --- | --- |
| Select | Click in the viewport or in the hierarchy |
| Select several | Ctrl + click |
| Select nothing | Click an empty place |
| Play and stop | F5. Stop brings back the scene exactly as it was. |
| Pause, and go on in single steps | F6, F7 |
| See what makes it slow | F8 |
| Move, rotate, scale | 2, 3, 4, then drag a coloured handle. 1 hides the handles. |
| In steps | Hold Ctrl while dragging: 0.5 m, 15 degrees, 10%. The magnet button does it always |
| Cancel a drag | Escape |
| Follow the object's own axes | The globe button |
| Move the camera | W, A, S, D, and Q and E for down and up. Shift is faster. |
| Look around | Right drag in the viewport. While flying it turns the head, otherwise it circles around a point. |
| Move sideways | Shift + right drag, or middle drag |
| Zoom | Mouse wheel |
| Focus on the selection | F |
| Add a key for the selected objects | K, or "Add key" in the timeline |
| Add a key for one value | The diamond beside it in the inspector |
| Preview the animation, without physics | Space |
| Move the playhead | Drag in the ruler |
| Move keys | Drag them. They land on every 0.05 s, with Ctrl anywhere |
| Select several keys | Drag a box around them, or Ctrl + click |
| Delete keys, change their easing | Del, or right-click them |
| Add a key on the way | Double-click in a row |
| Zoom the timeline | Wheel over the ruler, or Ctrl + wheel. Middle drag moves it |
| Import a model | Create > Import model, or the button in the Project panel. GLB is best. |
| Use a model of the project again | Drag it from the Project panel into the viewport, or double-click it |
| Add a light | Create > Sun, Moon or Lamp. Turn a sun to change where it shines. |
| Change the time of day | Select Sky and drag "Time of day". The moon and stars come out at night. |
| Let a day pass | Select Sky, then Ready-made > Day and night in the timeline. Press F5 or Space. |
| Change the weather | Select Clouds or Fog. The wind blows when the scene is played. |
| Add the whole sky to an older scene | Create > Sky |
| Make the picture finer or faster | The button with the stars above the viewport, or View > Picture quality: Fast, Smooth, or Best (4K) |
| Let clouds darken the ground | Select Clouds and raise Shadows |
| Hide sky, clouds and fog while working | The button with the sun and cloud above the viewport, or View |
| Change a material | Select a shape: colour, metallic, roughness and glow |
| Make something fall | Select it and set Physics to Moving |
| Create | The Create menu, or the Create button in the hierarchy |
| Change the parent | Drag an entry onto another in the hierarchy |
| Rename, duplicate, delete | F2, Ctrl+D, Del |
| Undo, redo | Ctrl+Z, Ctrl+Y |
| New, open and recent projects | File > Projects |
| Open a scene of the project | Double-click it in the Project panel |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Change a number | Drag it, or double-click it to type |

## Modeling

Select a shape and press **Tab**. The keys are those of Blender. Everything is also in the menu of
the right mouse button, and the most common tools are at the left of the viewport.

| To do this | Do that |
| --- | --- |
| Choose points, edges or faces | 1, 2 or 3 |
| Select | Click, or draw a box. Shift adds. Alt+click takes a whole line of edges |
| Select all, nothing, the rest, what is connected | A, Alt+A, Ctrl+I, L |
| Move, rotate, scale | G, R, S, or drag the coloured handles |
| Pull faces out, or an edge at an opening | E |
| Make a border inside faces | I |
| Cut edges off | Ctrl+B |
| Cut a line all around | Ctrl+R, then the mouse wheel for more, and click |
| Close a hole, or connect points | F |
| Make one point of several | M |
| Remove edges but keep the surface | Ctrl+X |
| Delete | X or Del |
| Also see and select what is behind | Alt+Z |
| Look around | Right drag. With W, A, S, D, Q and E held as well, the camera moves |

While a tool runs, the mouse sets how much. Press X, Y or Z for one axis, type a number for an
exact amount, and hold Ctrl for even steps. Click or Enter keeps the result, Esc or a right click
undoes it.

**Rounding** in the inspector makes a simple shape smooth: it is drawn with more and smaller
faces, while you go on modeling the few that you made. Create has a cylinder, a cone and a ring to
start from. Imported models cannot be modeled yet.

## Animation

1. Select an object and press K. The timeline now remembers where it is.
2. Move the playhead, and move the object. That sets the next key.
3. Press Space to see it move, or F5 to play the whole scene.

A value with keys gets a new key at the playhead whenever you change it. A value without keys
changes for all times. "Ready-made" has animations to start with.

When played, animated Fixed objects push others, like a lift or a door. Moving objects follow
physics, and their animation is ignored.

## Playing

While a scene is played, it has a green frame and cannot be changed. The camera works.

New shapes and models are Fixed: they are solid, but stay where they are. With None, others
pass through them. A fixed object inside a moving one becomes a part of it, such as the legs
of a table.

A scene without lights gets a neutral light, so that it is not dark. It goes away with the
first light of your own. Materials of models come from their files and cannot be changed yet.

## Effects

The Nex Particle System makes everything out of many small pictures. In the tab "Effects", click a
template: Fire, Explosion, Smoke, Sparks, Fountain, Rain, Snow, Magic or Fireflies. It appears in the
middle of the viewport. Or drag the template to where the effect should be. The tiles show what the
effects look like, and move while the mouse is over them. To make an effect larger, scale the group.

### Effects of your own

1. Click "New effect", or begin with a template that is close to what you want.
2. The panel "Emitters" shows the parts of the effect that is selected, each with its own picture.
   "Add emitter" adds one, also a single part of a template, such as the smoke of a fire. The eye
   switches one off, so that you can see the others alone. The three dots duplicate or delete it.
3. Click an emitter. The inspector has how many particles appear, how they move and what they look
   like. Hold the mouse over a name to see what it does.
4. "Save as template" keeps the effect in the project, under "My effects". Use it as often as you
   like. Saving under the same name replaces the template; effects already in scenes stay as they are.

For particles from a picture, set Look to Picture and import a PNG or JPEG file. Transparent parts of
the picture stay transparent. If it has several drawings in a grid, set Columns and Rows: each
particle then shows them one after the other during its life, blending from each to the next.

A template is a file in the folder `effects` of the project, and can be dragged into the viewport from
the Project panel as well. To use one in another project, copy the file, and pictures it uses together
with their `.nfasset` files.

The button with the flame above the viewport stops effects while you work. "Restart" in the panel
lets them begin again. In a game, they begin when it starts.

## When it is slow

Press F8 for the Performance panel. It shows how long each frame takes, and what the processor and
the graphics card do in that time. While it is open, pictures follow each other all the time.

"Speed test" tries the open scene with all three picture qualities for 15 seconds, while the camera
turns. "Copy results" copies them as text, for example for a bug report. The log file has them, too.
Nothing is sent anywhere.

## Files

Unsaved changes are copied once per minute. If Studio crashes, it offers them at the next
start.

Settings, recovery copies and the log are in `%APPDATA%\NEXFORGE` on Windows and in `~/.config/NEXFORGE` on
Linux.
