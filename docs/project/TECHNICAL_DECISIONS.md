# Technical decisions

New decisions go at the end. Do not rewrite an old one; add a new one that replaces it.

## Locked by the founder

C++20, CMake, monorepo, desktop first, Windows and Linux first. Our own renderer with
Vulkan as its first backend, DirectX 12 and Metal later. Dear ImGui for early tools.
Jolt Physics behind our own adapter. glTF 2.0 and GLB for interchange, OpenUSD later.
SQLite for asset metadata. Apache License 2.0, subject to legal review.

Changing one of these needs a technical justification and the founder's agreement.

## ADR-0001: GLFW for windows

We need windows on Windows, X11 and Wayland. Writing that ourselves would take months
and add nothing users notice. GLFW is small, free and does only this. SDL does more
than we need now, but is the likely replacement if we need gamepads or audio devices.

It is used in one file, behind `Platform` and `Window`.

## ADR-0002: Result instead of exceptions

Failures such as "no GPU" or "file missing" are normal and callers have to deal with
them. Returning them makes that visible in the function's type. `std::expected` would do,
but it is C++23, so `nf::Result` is a small substitute that can be swapped later.

## ADR-0003: Load Vulkan at run time

Through volk. NEXFORGE can then start on a machine without Vulkan and explain the
problem, where a normally linked program would only show a missing DLL. Contributors
do not need the Vulkan SDK.

## ADR-0004: Dependencies through FetchContent

Pinned to a commit and checked by hash. It needs no package manager, no submodules and
no copies in the repository. The cost is a network connection for the first configure,
and `FETCHCONTENT_SOURCE_DIR_<NAME>` covers offline use. Reconsider when there are more
than about ten dependencies.

## ADR-0005: Vulkan 1.3 is the minimum

Dynamic rendering and synchronization2 are core in 1.3. Without them the renderer needs
render pass and framebuffer objects and a harder synchronisation API, which is a lot of
code to write, test and later remove.

The cost is older hardware. As a rough guide it excludes NVIDIA GPUs before the GTX 750
and 900 series, such as many GT 710 and GT 730 cards, whose last drivers stop at
Vulkan 1.2. Those are still in use on low-cost PCs, which matters for this project.
`nexforge_triangle --list-gpus` tells what a machine has.

If many contributors are affected, 1.2 with extensions may be possible, but each GPU
would have to be checked. Revisit this before Foundation 0.1 is released.

## ADR-0006: GLSL, compiled during the build

With glslang, embedded in the program as SPIR-V. This avoids committed binaries and
files that go missing at run time. Shader reloading and a shader language that also
targets DirectX 12 and Metal, for example Slang, are to be decided when materials need
them.

## ADR-0007: The renderer does not know about windows

It accepts a `VulkanSurfaceProvider`, or nothing to render offscreen. Rendering can be
tested without a desktop, and the editor can later render into a panel.

## ADR-0008: One queue

NEXFORGE uses one queue that can draw and present. A GPU on which these are separate is
rejected with a message. We know of no desktop GPU like that. Separate transfer or
compute queues will be added when a measurement shows a benefit.

## ADR-0009: Our own PNG writer

About 100 lines without compression, enough for screenshots and tests. Reading images
will need a real library, and that library should replace this.

## ADR-0010: Vulkan Memory Allocator

GPU memory comes in large blocks that have to be divided up, because drivers limit the
number of allocations. Doing this well is difficult, and AMD's allocator (MIT) is widely
used and documented. It is used in one file, behind `Buffer` and `GpuImage`.

## ADR-0011: Our own math types

Vectors and matrices appear in nearly every public interface, so a library used for them
could never be replaced. We need little: about 200 lines so far, tested against known
values. The conventions are part of the types. The alternative was GLM (MIT). If the
library grows beyond what we can test well, for example with SIMD, reconsider that.

## ADR-0012: Per-object data in push constants

*Replaced by ADR-0023.*

A transform, a normal matrix and a colour fit exactly in the 128 bytes that every Vulkan
device offers. This needs no descriptor sets or per-frame buffers. It leaves no room for
materials and is not suited to very many objects, so it will be replaced when textures
arrive in step 7.

## ADR-0013: The edited scene is a tree of our own, not yet an ECS

The plan asks for an entity-component system. An ECS pays off when thousands of entities
are updated every frame. Editing needs other things first: a strict tree with order,
permanent IDs, and exact saving and undo. EnTT (MIT) provides none of these, so they would
have to be built on top of it either way.

So `Scene` stores entities with optional components in a simple way. How it stores them is
hidden, and can change. The ECS for running games is decided in step 8, together with the
isolated Play world, which is a separate copy anyway. By then we can measure with physics.

## ADR-0014: Scenes are JSON text

It can be read, compared and merged, and tools exist everywhere. It is larger and slower
than a binary format, which matters for published games, so those will get a packed format
of their own. nlohmann/json (MIT) reads it, in one file. We write it ourselves to control
the layout.

## ADR-0015: Ray draws interfaces from plain triangles

Dear ImGui comes with a Vulkan backend. Using it would have exposed Vulkan to the editor and
tied it to one graphics API. Instead Ray accepts textured triangles in a neutral form
(`UiDrawData`), and can draw a view into a texture (`OffscreenView`), which the viewport
panel shows. Both will work the same way with DirectX 12 and Metal. The cost is about 400
lines of our own.

## ADR-0016: Undo with commands

Each change stores what is needed to apply and revert it. Copying the whole scene for every
step would be simpler but too slow for large scenes. Commands name entities by permanent ID,
since undoing a deletion creates them anew. A test makes thousands of random changes and
checks that undoing and redoing them gives identical files.

## ADR-0017: Our own file dialog

Native dialogs need a separate implementation or library per system. A small one of our own
works everywhere and in tests. Users will miss the native one, so this should be replaced
later.

## ADR-0018: Picking and outlines on the CPU

A click tests the ray against the triangles of each object whose bounding sphere it meets.
Outlines are the edges between triangles that face the viewer and ones that do not. Both are
exact, need no GPU round trip, and can be tested without one. They will be too slow for
detailed imported models. Then picking needs a tree of bounding boxes, and outlines should
be drawn by the GPU.

## ADR-0019: Our own move, rotate and scale handles

ImGuizmo (MIT) is a common library for this. We need undo per drag, several objects, mirrored
parents and automatic tests, all of which would mean working around it. `Gizmo` contains only
math, so the tests drag every handle from dozens of directions.

Scaling always follows the object's own axes. Along other axes it would shear the object,
which a transform cannot express.

## ADR-0020: A project is a plain folder

With a small text file in it, and paths relative to it. The alternative, one large file or a
database, would work badly with Git and other programs. The asset database (SQLite) comes in
Foundation 0.2 and will be a cache that can be rebuilt from the folder.

Projects may come from strangers, so paths from files go through `Project::resolve()`, which
cannot lead outside. It does not follow up on symbolic links inside a project; this matters
once projects can contain code, and must be looked at again then.

## ADR-0021: W, A, S, D move the camera

The founder asked for this. Other editors use W, E and R for the tools and move the camera
only while the right mouse button is held. In Studio the keys always move it, and the tools
are on 1 to 4. The keys do nothing while typing or together with Ctrl.

## ADR-0022: cgltf and stb_image read models and pictures

cgltf is one C file without dependencies, and gives us the whole file to check ourselves.
fastgltf is faster and has a C++ interface, but brings a second JSON parser. stb_image is
limited to PNG and JPEG, the two formats of glTF. Our PNG writer (ADR-0009) stays, since it
only writes.

Models come from strangers. The loader never opens another file, checks alignment, sizes and
numbers, and limits how much memory a file can ask for. Damaged files are tested under the
sanitizers.

## ADR-0023: Object data in storage buffers, textures in one set per material

Each frame uploads all views, objects and lights in three buffers, and the draw's instance
number selects the object. The pipeline stays the same for all materials: what is missing is
replaced by a white picture. Bindless textures would save the binding of sets, but not every
GPU that we support has them.

Normal maps need no tangents: the shader derives them from how position and texture
coordinates change between pixels. This is exact for flat triangles and costs a little time.

## ADR-0024: The ID of an imported file is in a small file next to it

Scenes must survive files being moved (roadmap 0.2 asks for it), also when it happens outside
of NEXFORGE and through Git. A central list would conflict in every merge. A database would
have to be shared. The path as identity breaks with every rename. Unity shows that files next
to the assets work; unlike there, ours also remember the contents, and are only made for
files that are used. SQLite can come later, as an index that can be rebuilt.

## ADR-0025: A scene without lights gets one

Scenes of format 1 have no lights and must not become black, and beginners should see what
they build. The first light of the author replaces it.

## ADR-0026: Jolt behind `physics::World`, on one thread

Jolt was chosen by the founder. Its types stay inside `modules/physics/src`, so it could be
replaced. It is built for equal results on all computers, without AVX, which costs some
speed. Its thread pool keeps finished jobs until its threads get to run, and ran out of them
in fast tests. One thread handles about 1,000 touching boxes easily. When games need more,
write a job system of our own, which the engine needs anyway, and give it to Jolt.

## ADR-0027: Playing works on a copy

The alternative, restoring the scene after Stop, would have to know about everything that
could have changed. A copy cannot go wrong. It costs memory and a moment at the start for
very large scenes. Changing the scene while it plays is not possible for now, since it would
be unclear which of the two is meant.

## ADR-0028: The collider follows from what is seen

Beginners expect a sphere to roll like one without setting anything. Separate colliders,
which large games need for speed and for invisible walls, can come later as another
component that takes precedence.

## ADR-0029: Changing an animated value sets a key

The founder asked for a timeline. There are two common ways: a recording mode, in which every
change becomes a key, or keys only for values that have some already. The second has no mode
that one can forget to leave, and is explained in a sentence.

The scene that Studio edits is always the one at the playhead. The alternative, a separate
posed copy, would need everything (handles, picking, inspector) to know both. The price is that
the transform of an animated entity in the scene depends on the playhead, so commands keep the
whole state of an entity, and saving uses a copy at time 0.

## ADR-0030: Animated solid objects are driven, not simulated

They follow their keys exactly and push what is in the way. When the timeline begins again,
they are put back without pushing, or else they would hit things like a hammer. For Moving
bodies physics wins, since both at once cannot be true.

## ADR-0031: Inter and Lucide for the interface

Inter is made for small text on screens. Lucide has one style for all symbols. Both are free
for programs of any kind, and are downloaded from the npm registry at build time, like the
other dependencies. Colours, sizes and shared pieces are in `editor/src/ui`, and panels take
them only from there.

## ADR-0032: The sky is calculated, not a picture

The founder asked for sky, volumetric clouds, sun, moon and fog in every new project, like the
default level of Unreal Engine. A picture of a sky would be cheaper to draw, but the sun could
not move, and we would have to find pictures with a suitable licence. Air that is calculated
gives sunsets, night and matching light on objects from a single number, the time of day.

Known shortcuts: light scattered several times is an estimate, clouds throw no shadows on the
ground, and there is no automatic exposure as in a camera.

## ADR-0033: The sky is an ordinary group of objects

Sky, Sun, Moon, Clouds and Fog are entities with components, not settings of the scene. They can
be selected, animated, copied, undone and deleted like everything else, without another concept
to learn. The sun and the moon are below Sky, so its rotation is the time of day, and a day can
be animated with the timeline that exists already.

## ADR-0034: Clouds rest while nothing plays

They could drift all the time in the editor. But then every frame would need the most expensive
part of the picture, on laptops too, only to watch the clouds while placing a chair. They move
with the time of the scene: when it is played or previewed.

## ADR-0035: Smooth edges with four samples, and twice the size for the best quality

The founder saw steps on all edges. Filters such as FXAA only blur them. Temporal methods are
cheap and very smooth, but need the motion of every object and leave trails. Four samples for
each pixel work on every GPU and are exact, and drawing at twice the size smooths what they
cannot reach. Our renderer lights objects while drawing them, so both fit without changes
elsewhere. Look at temporal methods again when the GPU has much more to do.

The default follows the graphics card: Best for separate cards, Smooth for others, Fast without
one. If moving pictures stay below 24 per second for two seconds, Studio goes one step down,
except when the user chose the quality. Clouds are coarser while something moves.

## ADR-0036: Modeled meshes are plain lists of points and faces that never change

Modeling programs often use half-edges, which make walking along a surface quick but every tool
complicated. Our tools take a whole mesh and return a new one, and look up edges when they need
them. That costs some time on large meshes, but each tool is a function that can be tested on its
own, undo keeps the old mesh instead of recording what happened, and a tool that follows the
mouse starts again from the beginning every time, so errors do not add up. If meshes with hundreds
of thousands of faces become usual, look at this again.

The mesh is part of the shape in the scene file. So it can be merged and needs no file of its own.
When several objects should share a mesh, it can become an asset.

`scene` may use `geometry` since then, because a scene now contains meshes.

## ADR-0037: The keys of Blender for modeling

The founder asked for modeling like in Blender. Its keys are the ones that most people know, and
countless lessons teach them. In the rest of Studio, W, A, S and D move the camera. While modeling,
letters are tools, and the camera only moves while the right button is held, as in Unreal. Every
tool also has a button or a place in the menu, so nobody has to know a key.

## ADR-0038: Measuring is always on, and a person can send the result

Frames are measured in every build, with a dozen clock readings on the GPU per frame. That costs
next to nothing, and there is no special build that behaves differently. The times of the parts
follow each other without gaps, so together they are the time of the frame, although a GPU works on
several things at once. Waiting for the screen counts for no part.

NEXFORGE sends nothing anywhere. Instead, the speed test gives a short text to copy, with the name
of the GPU and the times. Whoever has a slow computer decides whether to show it to somebody.

## ADR-0039: One command for all equal shapes

Each frame, objects are sorted into batches of the same mesh and material. What is outside of the
picture, or cannot throw a shadow into it, is left out by comparing balls around the objects with
what the camera sees. A list of numbers tells the shaders which object an instance is, so the four
shadow pictures and the main one share the data of the objects. The batches keep the order in which
objects first appear, so a scene gives the same picture every time.

Doing this on the GPU would allow far more objects, but is much more work and harder to look into.
With 5,000 cubes, it takes 2 ms of the CPU. Look at this again for scenes with 50,000 objects.

## ADR-0040: Nex particles follow from the time alone

Most particle systems move each particle a little in every frame. Ours calculates its place from
its age. So the timeline can be dragged to any time, a game runs the same at every speed, tests can
compare pictures, and 160,000 particles cost the CPU as little as one. The price: a particle cannot
remember anything. It cannot bounce off objects, and when an emitter moves, its particles move
along instead of leaving a trail. When games need those, add a second kind that keeps state on the
GPU, and leave this one as it is.

Ready-made effects are groups of ordinary entities, as the sky is (ADR-0033).

## ADR-0041: A tab for each kind of work

The founder asked for tabs like those of Blender, a larger viewport, one column at the right for the
hierarchy and the inspector, and colours after a picture of his. A tab only exists for what
NEXFORGE can do. So there is none for painting weights or materials until that works. Each tab
keeps its own arrangement of panels in its own file.

## ADR-0042: An effect is a small scene, and its picture is drawn, not stored

A template that somebody made is a scene file with one entity at the top. There is no second format
to read, check, document and keep compatible, and an effect may hold anything a scene can, such as a
lamp. Using it copies it into the scene. A link that follows later changes of the template would be
better for large projects, but it needs rules for what a scene may change, the same as for prefabs.
Build both together.

The pictures of effects are rendered when they are needed. So they always show what the effect looks
like now, no picture files clutter the project, and one that the user changed is right at once.

## ADR-0043: Graphs become GLSL, and glslang is part of Studio

Materials made of nodes could also be interpreted by one large shader, which needs no compiler. But that
is slow on the GPU in every frame, for every pixel. So each graph becomes a shader of its own.
Writing SPIR-V ourselves would save a dependency and cost a lot of work and mistakes. glslang was
already used for building, is made by Khronos, and adds about 3 MB. It is used in one file.

Numbers are data and not code, so dragging a slider compiles nothing. Games that are exported later
can contain the finished shaders instead of the compiler.

## ADR-0044: Materials save themselves

A scene is saved when the user says so. A material is used by many scenes and shows everywhere at
once, so a version that is seen but not saved would be confusing, and a second kind of unsaved
changes would need its own questions when closing. So changes go into the file after a moment of
rest. Undo brings everything back, also after another material was open. Git keeps older versions.

## ADR-0045: Glass sees a copy of the solid things

The founder asked for the blend modes, shading models and inputs of Unreal. Glass that bends what
is behind it needs to read the picture while it is being made. So everything solid is drawn first and
copied once, and all glass reads that copy. This costs one copy and its smaller versions, and only
in pictures that have such a material. The price: glass does not see other see-through things behind
it. A copy before each piece of glass would solve that, but takes far longer with many of them.

See-through objects are sorted by their centre. Large ones that go through each other can be in the
wrong order. Sorting single pixels needs much more memory and is not worth it yet.

## ADR-0046: Only inputs and settings that do something

Unreal has more entries than are offered here. An entry that does nothing would be a lie, so these
are missing until what they need exists: tessellation, hair, eyes, water as a shading model,
subsurface profiles, decals, materials for the whole picture, and material instances. Inputs that
the present settings do not use are grey, keep their connection, and make no code.

## ADR-0047: Bones are entities, and bend meshes before drawing

A skeleton could be a file of its own with its own editor. As entities, bones get everything that
Studio has already: the hierarchy, handles, keys and undo. A skeleton hangs below its object. Its
root undoes the object's scale, or turning a bone would shear a stretched object.

Meshes are bent by a compute shader into ordinary vertex buffers. The other way, doing it in every
vertex shader, would need a second version of each, also of those made from materials. The price is
memory for a second copy of the vertices of each bent object.

Weights belong to the object in the scene and not to the shape or the model file. So imported models
can be bound without changing their files. If a file changes so that it has another number of points,
its weights are ignored until it is bound again.

Automatic weights spread like heat from the nearest bone (Baran and Popović, "Automatic Rigging and
Animation of 3D Characters", 2007). Instead of testing what a bone can see, bones outside of the
surface count as farther away, which is much faster.

## ADR-0048: Water is a surface made of waves, with ripples on top

The sea could be calculated with an FFT (Tessendorf, "Simulating Ocean Water", 2001), which looks richer
from high up. Here 24 waves with different directions are added up (Gerstner waves). The same few lines
run on the CPU, so physics knows the exact height anywhere at any time without asking the GPU, and the
same scene plays the same way everywhere. Only the 12 longest move the surface, the others change how
it reflects light. Waves that are smaller than a pixel become roughness instead of flickering.

Ripples cannot be known in advance, so they are simulated on the CPU as a grid of up to 160 x 160
columns that pull at their neighbours. Water that is larger than 40 m has them only around its middle.
The waves do not feel the ripples, and floating things do not either: both would make it easier for
the simulation to rock itself up, for little that one can see.

Water is drawn after solid things, from a copy of the picture and its depth, as in ADR-0045. So it knows how deep
it is at each pixel. Reflections look for objects in the same picture. What is outside of it, or behind
something, cannot be mirrored, and the sky is shown instead. Drawing the scene a second time
for each water would solve that at twice the cost.

Buoyancy comes from the part of each shape that is below the surface (Jolt). Things with less than a
twentieth of the density of water are treated as if they had that much, because at 60 steps per second
they would be thrown out of the water.

## ADR-0049: Particles are made of modules, and live through their life in every frame

The founder asked for a particle system that works like Niagara. Its way to think is now ours: effects
of emitters, emitters of modules in groups, and values that are constant, random, curves or formulas.
Unreal turns each emitter into a shader of its own. Here, one shader goes through a list of operations,
and formulas are steps for a small calculator. It is slower for complicated emitters, but every change
is visible at once, nothing has to be compiled while somebody works, and the same lists can be
checked on the CPU.

ADR-0040 stays valid: particles follow from the time alone. Forces such as vortices have no exact
solution, so the compute shader lets each particle live through its life in every frame, in up to 120 steps.
Emitters whose forces are the same everywhere still need only one. So the timeline can be dragged, and
a picture is the same at any speed. The price is that particles still move along with their
emitter, and cannot bounce off objects. Emitters that start at the particles of others follow those the
same way: first the life of the other particle, then the own one.

Compilers put a copy of a function wherever it is called. With everything called where it was needed, a
software renderer took over half a minute to prepare this shader. Now there is one place for each
large function. A form with loops over the inputs was shorter still, but crashed in Mesa 25.2.8.

## ADR-0050: Effects are files that scenes refer to

Until now, a saved effect was copied into the scene. Now a scene has a reference to the file, like for
materials, and follows when it changes. "Unpack" makes a copy for the cases where that is not wanted.
The ready-made templates have no file and are still copied.

An open effect is a second `Document` beside the scene, so undo, selection and all panels work
without knowing about it. It is saved by itself after half a second of rest, like a material.

## ADR-0051: Deleting a file in Studio moves it to a folder of the project

The system's own trash works differently everywhere, and Ctrl+Z does not reach files. So deleted
files go to `.trash` in the project, together with the record of their ID: whoever moves them back has
all references again. Studio says beforehand which files still use them.
