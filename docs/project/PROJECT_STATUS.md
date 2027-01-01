# Project status

Last updated: 2027-01-01. Foundation 0.1, steps 1 to 11 of 12 are done, and the measuring part
of step 12. The founder then put a new look and effects first.

## What works

- Builds with pinned dependencies. The Vulkan SDK is not needed.
- Logging, errors, math, and handles that detect use after destruction.
- Opens a window; handles resizing, closing, a few keys and the mouse.
- Finds GPUs, explains why one is unsuitable, and picks the best one.
- Draws meshes with textures and physically based materials, lit by directional and point
  lights, in a window or offscreen.
- A sky with sun, moon, stars, volumetric clouds and fog in every new project; the time of day;
  shadows.
- Modeling of points, edges and faces, with the keys of Blender, and smooth surfaces.
- Imports glTF 2.0 models with their materials and pictures. Scenes find them again after
  their files were moved or renamed.
- Makes cubes, spheres and planes.
- Scenes: entities with permanent IDs, names, transforms and shapes in a hierarchy.
- Saves scenes as text files and loads them, with clear errors for damaged ones.
- An orbit camera with orbit, pan and zoom.
- NEXFORGE Studio: viewport, hierarchy, inspector, console; create, rename, duplicate, delete
  and reparent entities; edit transform, shape and colour; undo and redo; new, open, save.
- Selecting one or several objects by clicking; moving, rotating and scaling them with
  handles, along world or local axes, with snapping; a ground grid.
- Projects: start screen, recent projects, files panel, recovery after a crash.
- Moving the camera with W, A, S, D, Q and E.
- Animation of position, rotation and scale with a timeline: keys, easing, preview, undo.
- Physics: fixed and moving objects, with Play, Pause, Step and Stop.
- A Performance panel: where the time of a frame goes on the CPU and the GPU, and a speed test
  whose result can be copied.
- The Nex Particle System, with twelve templates such as fire, explosion and fireworks. Effects are files with
  any number of emitters, each a stack of modules with curves, gradients and formulas, as in Niagara.
  Scenes refer to them. The tiles show what each effect looks like.
- A Project panel that makes, renames, duplicates, moves and deletes folders, materials, effects and scenes.
- Materials made of connected nodes, for shapes and models: almost 90 kinds of nodes, six blend modes
  from solid to glass, eight shading models, refraction, moving surfaces, pictures, patterns, a live preview, templates, and files in the project that several objects share.
- Rigging of shapes and imported models: ready-made skeletons for people, animals and chains, joints to
  drag, automatic weights, a brush for weights on both sides, and posing with keys on the timeline.
- Water: pools, lakes and an endless sea, with waves, foam, reflections of what is in the picture, and a view
  from below. While a scene is played, light things float, heavy ones sink, and both make ripples.
- Tabs for scene, modeling, rigging, materials, animation, effects and game, and the speed in the viewport.
- Draws equal shapes together, and leaves out what cannot be seen.
- Saves a frame as PNG.
- Tests check the rendered pixels and fail on any Vulkan validation message.

[BUILD_STATUS.md](BUILD_STATUS.md) says what has been tested and what has not.

## What does not exist yet

Everything else. In particular: reflections of other objects anywhere but in water, liquids that are
poured, skeletons from imported files, scripting and plugins.

## Sessions

**2027-01-01, twentieth.** Particles made of modules, effects as files, and a Project panel that makes and
sorts files. Operating the real program found that the first picture of an effect took half a minute
with the software renderer, because the compiler had copied one large function many times, and
that rising smoke stuck to the ground.

**2027-01-01, nineteenth.** Water. The founder's PC has an NVIDIA RTX 3060. Pictures of the first version
showed what no test had: seas like a comb, holes at the edge of a lake, ghosts of objects beside
themselves, and ripples that were too weak to see. A test now compares the drawn surface with the one
that physics uses. The speed display had one part too few for the new one, which would have written
outside of its memory. The compiler checks that now.

**2027-01-01, eighteenth.** Rigging and weight painting. Bones are entities. The GPU bends meshes, and
tests compare it with the CPU. Using the real program showed that a brush stroke beside the object
selected the ground, that the object was too small to see its joints, and that Bind took 4 seconds for
45,000 points. Now it is under one.

**2027-01-01, seventeenth.** The founder asked for everything that the last node of Unreal's materials
has. Blend modes, shading models, refraction, world position offset and the other inputs now work,
and each is tested. What would do nothing is not shown, see ADR-0046.

**2027-01-01, sixteenth.** Materials made of nodes, after two pictures of Unreal that the founder sent.
Using the real program found a crash that no test had: the interface still showed a picture that was
replaced in the same frame. The renderer now keeps such pictures for one more frame.

**2026-12-31, fifteenth.** The founder asked for particles that users can make themselves, with
templates and pictures of them, as in Unreal. Materials made of nodes come next.

**2026-12-31, fourteenth.** The founder sent an anvil as the logo and a picture with new colours, and
asked for tabs, a larger viewport, hierarchy and inspector at the right, the speed in the viewport,
particles, materials made of nodes, rigging, weight painting and water. The first half is done.
NEXT_TASKS.md has the plan for the rest.

**2026-12-31, thirteenth.** Measuring came first in step 12, and paid off the same day. The sky was
painted again for every frame in which the camera turned, because of rounding errors in its height.
And almost all of the CPU's time with many objects went into separate draw commands. With 1,000
cubes, the CPU now needs 2.4 ms per frame instead of 12.6, and 4.6 instead of 45.7 with 5,000.
Nobody has measured a real GPU yet.

**2026-12-30, twelfth.** The founder made the repository public and asked for modeling like in
Blender. It became step 11, and profiling and release step 12. All 4,095 ways to bevel edges of a
cube are tested. The validation layer reported a wrong order when meshes were replaced quickly in
a window; the order is now stated explicitly. A tool started before the mouse was ever in the
window got a place that is not a number.

**2026-12-30, eleventh.** The repository went to GitHub, as a private one. The first Visual Studio
build found a comparison that it calls ambiguous, in two places, and two implicit conversions in
a test. All CI jobs pass since then.

**2026-12-30, tenth.** The founder asked for sky, volumetric clouds, sun, moon and fog in every
new project, so step 10 became these and shadows. Profiling and release moved to step 11. A test
showed that a fully covered sky was dark blue instead of grey. The founder then found the viewport pixelated. Edges are
smooth now, and Studio has a choice of qualities. Pictures of the Windows program showed green
specks at the edge of the sky, but only on a busy computer: clouds blended in a tiny part of a
pixel that was never painted. Painting invalid numbers magenta led to the cause.

**2026-12-29, ninth.** The founder asked for a better interface and a timeline, so step 9
became these two, and profiling and release moved to step 10. A test for the timeline found
that Delete removed the object instead of its key after undo and redo.

**2026-12-29, eighth.** Step 8: physics and playing. Jolt's thread pool ran out of jobs in
quick tests, so physics uses one thread for now, which is fast enough. Breaking the code
showed two weak tests: `doctest::Approx` has an absolute part in its tolerance, so it says
little about numbers far below 1, and a test pressed Ctrl+Z before looking for the damage.

**2026-12-29, seventh.** Step 7: glTF import, textures, materials, lights, asset IDs, scene
format 2. The session was interrupted halfway, and its uncommitted work was reviewed and
continued. Breaking the code on purpose showed that no test noticed when views shared their
lights, or when a normal map was read as a colour picture. Both have tests now.

**2026-12-28, sixth.** Step 6: projects, start screen, files panel, recovery, and flying with
W, A, S, D. A test found that a new Studio with the same process ID as a crashed one deleted
its own recovery copy.

**2026-12-28, fifth.** Step 5: picking, outline, grid, several selected objects, and the move,
rotate and scale tools.

**2026-12-28, fourth.** Step 4: NEXFORGE Studio. Ctrl shortcuts were lost at random when
frames took long, because ImGui saw the letter and the release of Ctrl at once. Automated
tests missed it; operating the real window with simulated input found it. There is a test now.
Always operate the real program as well.

**2026-12-28, third.** Step 3: entities, hierarchy, scene files, scene renderer. The round
trip test found that JSON readers turn "-0" into "0". The ECS was postponed on purpose; see
ADR-0013.

**2026-12-28, second.** Step 2: math, meshes, GPU memory, depth buffer, mouse and camera.
The test for freeing meshes safely did not detect the mistake it was written for, because
uploading a mesh waits for the GPU. It was found by breaking the code on purpose. Do that
for every new test that guards against a timing problem.

**2026-12-28, first.** Repository, build system, window, Vulkan, first triangle.
Synchronisation validation found a barrier that was not linked to the semaphore that
presenting waits for, although the picture looked right. The leak checker blamed NEXFORGE
for memory that the driver keeps; the `asan` tests now keep drivers loaded.
