# NEXFORGE Studio

The editor. [docs/architecture.md](../docs/architecture.md) describes how it is built.

The tabs at the top are for different kinds of work. Each has its own panels, which stay where you
put them.

| Tab | For |
| --- | --- |
| Scene | Building the world. The files of the project are at the bottom |
| Modeling | Changing a shape. Starts right away if one is selected |
| Rigging | Giving shapes and models bones, and painting which place follows which bone |
| Materials | Making surfaces out of connected nodes |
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
| Change how a shape looks | Select it: colour, metallic, roughness and glow. Or give it a material made of nodes, see below |
| Make something fall | Select it and set Physics to Moving |
| Create | The Create menu, or the Create button in the hierarchy |
| Change the parent | Drag an entry onto another in the hierarchy |
| Rename, duplicate, delete | F2, Ctrl+D, Del |
| Undo, redo | Ctrl+Z, Ctrl+Y |
| New, open and recent projects | File > Projects |
| Open a scene of the project | Double-click it in the Project panel |
| New, open, save, save as | Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S |
| Change a number | Drag it, or double-click it to type |

## Water

Choose Create > Water:

- **Pool** comes with walls and a floor.
- **Lake** is 60 x 60 m. Its scale is its size, and Y its depth. Turn it, but it always stays level.
- **Sea** reaches the horizon. Model the ground higher or lower than it to make islands and beaches.

The inspector has the waves, the colour, how far one sees in the water, and the foam. Short and high waves
get foam. To see the water move, leave the flame button above the viewport on. Move the camera below the
surface to dive.

Press F5, and everything with Physics on Moving falls in, floats or sinks, and makes ripples. Under
"Made of", choose wood, ice, stone or metal. That works out the mass from the size, and below it says how
deep the object floats. `examples/projects/harbour` shows all of it.

## Rigging

Select a shape or an imported model and open the tab Rigging. The panel at the left leads through it.

1. **Bones.** Choose a skeleton: Human, Animal, Chain, or one bone to begin your own. Human looks for
   the hands and feet by itself. The model should stand upright and look along the blue Z axis. Drag
   the round joints to where the object bends. Joints of bones that end in .L and .R move together.
   E adds a bone to the selected one, Del removes it and keeps its children.
2. **More points.** A simple shape has few points, and can only bend there. A cube needs this three
   times.
3. **Bind** works out which point follows which bone.

Then turn the bones in **Pose**. K puts a key on the timeline, "Key for all" does it for every bone.

**Paint** shows how strongly each place follows the selected bone, from blue for not at all to red
for completely.

| Brush | How |
| --- | --- |
| Paint | Drag |
| The opposite | Hold Ctrl |
| Smooth | Hold Shift |
| Size | [ and ] |
| Another bone | Alt + click it, or choose it in the list |

"Bones" puts the object back to rest, so that the skeleton can be changed. That is not possible while
bones have keys. Modeling goes on with a shape at rest, and new points get weights from around them.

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

## Materials

The tab "Materials" has the preview at the top left, the details of what is selected below it, and the
nodes in the large area. Without an open material, it shows all that there are, and templates to
begin with: Bricks, Tech tiles, Brushed gold, Rusty metal, Marble, Car paint, Glass, Frosted glass,
Jade, Velvet, Waving cloth and Lava.

From your own pictures:

1. Click "Plain", then "Import" in the Project panel below, for each picture. Studio sees from names
   such as `wall_normal.png` or `wall_roughness.png` what they are for. "Meaning" in the details
   changes that. If dents look like bumps, the normal map is one for DirectX.
2. Drag a line from RGB of each picture to Base colour, Roughness and Normal.
3. Drag from UV into the empty space and choose TexCoord. Its tiling makes the texture smaller. For
   floors and walls, take World coordinates instead: it is measured in metres, so that the size of the
   object does not matter.
4. Select an object in the tab Scene, come back, and click "Use on selected object". Or drag the
   material from the Project panel onto an object, or choose it in the inspector.

| Action | How |
| --- | --- |
| Add a node | Right click, and type a part of its name. Or click while holding a key: 1 number, 2 two numbers, 3 colour, T texture, U TexCoord, A add, M multiply, D divide, L lerp, E power, O one minus, P panner |
| Connect | Drag from a dot to another one. Into the empty space, it asks for a new node |
| Take a line away | Drag its end off the input, or Alt + click the dot |
| Move the view, zoom | Right or middle drag, mouse wheel |
| Show all nodes, or the selected ones | Home, F |
| Select several | Drag a box, or Ctrl + click. Ctrl+A for all |
| Copy, cut, paste, duplicate, delete | Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+D, Del. Also into another material |
| A frame with a title around the selected nodes | C. It takes them along when it is moved |
| Put the nodes in order | The button beside the one for comments |
| Undo | Ctrl+Z. In this tab it only concerns the material |

The arrow at the right of a title hides what is not connected.

The colour of a dot says how many numbers it has: green one, light blue two, yellow three, purple four,
white any. Dots for single colours are red, green and blue, and a dark blue one is a whole picture. A node with a red frame has a problem, which is written below it. The rest keeps working.

Changes are seen at once, also in the scene, and are saved by themselves after a moment.

Click into the empty space to see the settings of the whole material. They decide which inputs of
the last node count; the others are grey.

| Blend mode | For |
| --- | --- |
| Opaque | Solid things |
| Masked | Leaves, fences and nets: holes where Opacity mask is below the clip value |
| Translucent | Glass, water and smoke. Opacity says how solid it is |
| Additive | Fire, holograms and light rays: only adds light |
| Modulate | Coloured filters: multiplies what is behind |
| Alpha composite | Pictures whose colours were already multiplied with their alpha |

| Shading model | For |
| --- | --- |
| Default lit | Most things |
| Unlit | Screens and signs: shows its emissive colour in any light |
| Subsurface | Wax, jade and ice. Opacity says how dense it is |
| Skin | Skin: red light goes farthest |
| Clear coat | Car paint and varnish, with a strength and roughness of the coat |
| Two sided foliage | Leaves and paper: light shines through |
| Cloth | Velvet and wool, with a colour for the fuzz |
| Thin translucent | Coloured glass. Needs a see-through blend mode |

See-through materials can bend what is behind them: by an index of refraction (1.33 for water, 1.5
for glass), only where a normal map has details, or by a part of the picture. A rough one blurs it.

World position offset moves the surface in metres, and its shadow with it. Connect Time and Sine to
let it wave. Picking and physics still use the shape as it was.

"Object colour" gives the colour from the inspector, so that one material fits objects of many colours.
"Object position" and "World position" let patterns go around corners without a seam. What uses Time
or Panner moves.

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
first light of your own. Materials of models come from their files. A
material made of nodes can replace them, for the whole model.

## Effects

The Nex Particle System makes fire, explosions, rain and more. In the tab "Effects", click a template:
Fire, Explosion, Smoke, Sparks, Fountain, Rain, Snow, Magic, Fireflies, Fireworks, Tornado or Portal. It appears in
the middle of the viewport. Or drag the template to where the effect should be. The tiles show what
the effects look like, and move while the mouse is over them. To make an effect larger, scale the group.

### Effects of your own

It works like Niagara in Unreal Engine: an effect has emitters, and an emitter is a stack of modules.

1. Right-click a template and choose "New effect from this", or click "New effect". It becomes a file
   in the folder `effects` of the project and opens. The viewport, hierarchy and undo now belong to the
   effect. The arrow at the top left of the panel "System" leads back to the scene.
2. "System" shows the emitters side by side, each with its picture and its modules. "Add emitter" adds one, also
   a single part of a template, such as the smoke of a fire. The eye switches one off, so that you
   can see the others alone. Double-click the name to change it.
3. The plus beside a group adds a module. Click a module to see its settings in the inspector. The box
   switches it off. Drag it to change the order. Right-click it to duplicate or delete it, or for its
   usual values.
4. The button behind a setting says where its value comes from:

| Button | Value |
| --- | --- |
| = | The same for each particle |
| ? | Random, between two values |
| ~ | A curve over the life of the particle. Drag its points. Double-click adds one, right-click removes one. Colours have a gradient instead |
| fx | A formula, such as `1 + sin(age * 6) * 0.5`. "What can I use?" lists all names |

[docs/nex-particles.md](../docs/nex-particles.md) describes every module.

The file is saved by itself. Drag it from the Project panel or from "My effects" into the scene, as often as you
like. All of them follow when you change the file. "Unpack" in the inspector turns one into a copy
that does not. "Save as effect" makes a file out of an effect in the scene.

For fireworks, one emitter begins where the particles of another die: add the module "Spawn from
other" and choose the other emitter. The template Fireworks shows how. Lines behind particles come from
the module "Trail renderer".

For particles from a picture, set the look of "Sprite renderer" to Picture and import a PNG or JPEG file.
Transparent parts of the picture stay transparent. If it has several drawings in a grid, set Columns
and Rows: each particle then shows them one after the other during its life.

The button with the flame above the viewport stops effects while you work. "Restart" lets them begin
again. In a game, they begin when it starts.

## Files of the project

The Project panel works like the Content Browser of Unreal. With enough space, all folders are at its left.

| Action | How |
| --- | --- |
| Make a folder, material, effect or scene | "New", or right-click between the files. Then type its name |
| Open | Double-click. Effects and materials open in their tabs |
| Use in the scene | Drag it into the viewport |
| Rename | F2, or right-click |
| Duplicate | Ctrl+D, or right-click |
| Move | Drag onto a folder, also in the path above or in the list at the left |
| Select several | Ctrl + click |
| Delete | Del, or right-click. Studio says what still uses it |

Scenes still find everything after it was moved or renamed. Deleted files are in the hidden folder
`.trash` of the project. Move one back with its `.nfasset` file, and everything finds it again.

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
