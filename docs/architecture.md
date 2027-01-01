# Architecture

This describes what exists. Plans are in [roadmap.md](roadmap.md), and the reasons
behind choices are in [TECHNICAL_DECISIONS.md](project/TECHNICAL_DECISIONS.md).

## Layers

```
examples/, editor/
        |
        v
modules/scene_renderer        modules/scene_physics
        |          \            /          |
        v           v          v           v
   modules/ray      engine/scene     modules/physics
        |
        v
engine/model, engine/geometry, engine/platform (interface only)
        |
        v
engine/core (everything uses it)
```

An arrow means "may use". Nothing may use something above it.

- **engine/core** uses the standard library, and stb_image for reading pictures.
- **engine/geometry** has mesh data, shape generators and the modeling tools, without any GPU
  code. A tool is a function from one mesh to another.
  It also has the weights of bones: working them out, painting them, and bending a mesh.
- **engine/model** reads glTF files into meshes, materials and pictures in main memory.
- **engine/project** has project folders, the paths inside them, and the IDs of imported
  files. It does not know what is in the files.
- **engine/scene** has entities, their hierarchy, scene files and the orbit camera. It
  knows nothing about drawing. Modeled meshes are part of a scene, so it uses
  engine/geometry.
- **modules/scene_renderer** turns a scene into a list of things to draw, loads the models
  that it uses, and finds out what is under the mouse.
- **modules/physics** moves bodies. It is the only place that knows Jolt Physics.
- **modules/scene_physics** plays a scene: it makes bodies from entities, and moves the
  entities along with them.
- **engine/platform** has two CMake targets. `nexforge::platform_api` holds just the
  interfaces. `nexforge::platform` is the GLFW implementation.
- **modules/ray** uses `platform_api`, so rendering works without a window library.
  The tests, and later the editor viewport and command-line tools, rely on this.

`tools/check_architecture.py` runs with the tests and fails when an include breaks
these rules, or when a public header exposes Vulkan or GLFW.

## Core

**Errors.** A function that can fail in a correct program returns `nf::Result<T>`
or `nf::Status`. An `nf::Error` has a code, a message for a person, and the place in
the source where it was created. NEXFORGE code does not throw. Running out of memory
is not handled and ends the program.

**Logging.** `nf::log::info("ray", "Using {}", name)` goes through one `Logger` to any
number of sinks. Records below the minimum level are dropped before they are
formatted. The logger is safe to use from any thread.

**Math.** `math.hpp` states the conventions at the top: right-handed, Y up, metres,
radians, column vectors, reversed depth. Everything follows them.

**Handles.** `HandlePool` stores items and gives out handles with a generation number.
A handle to something destroyed is detected, even when its slot is in use again.

## Platform

`Platform` is the window system and `Window` is one window. Input arrives as a list
of events that the application takes once per frame. Both must be used from the main
thread, which operating systems require.

`VulkanSurfaceProvider` is the only link between windows and the renderer. It
passes Vulkan handles as plain integers and pointers, so neither side has to
include the other's headers.

## Scene

An entity has two names. `EntityId` is 128 random bits and permanent: files, undo and
references between entities use it. `Entity` is a handle that is fast but only valid in one
`Scene` in memory.

`Scene` is what the author edits. Its functions refuse anything that would make it invalid,
such as an entity below itself or a position that is not a number, so whatever is in a
`Scene` can be saved and loaded again. Files may come from anywhere and are checked
completely. The format is described in [scene-format.md](scene-format.md).

## Ray

`Renderer` is the public class. Everything Vulkan is in `modules/ray/src/vulkan/`:

| File | Responsibility |
| --- | --- |
| `instance` | Loads Vulkan; routes and counts validation messages |
| `gpu_selection` | Which GPU to use, as a pure function |
| `device` | GPU inspection, logical device, memory allocation |
| `swapchain_policy` | Format, present mode, size and image count, as pure functions |
| `swapchain` | Window surface and swapchain |
| `allocator` | Buffers and images; the only user of the memory library |
| `mesh_store` | Uploading, finding and safely freeing meshes |
| `texture_store` | Textures, including ones that views are drawn into |
| `material_store` | Sets of textures and numbers that surfaces use |
| `shader_compiler`, `shader_store` | Turn the code of materials made of nodes into shaders, and keep them |
| `atmosphere` | What the CPU works out about sky and shadows. Needs no GPU, so unit tests cover it |
| `environment` | Paints sky, clouds and shadows into images, and the background |
| `scene_buffers` | Views, objects and lights of a frame, for the shaders |
| `grid_pass` | The ground grid |
| `ui_pass` | Draws interface triangles over the picture |
| `uploader` | Runs short GPU copies and waits for them |
| `image_use` | Barriers between the ways an image is used |
| `mesh_pass` | The pipeline that draws meshes |
| `readback` | Copying a finished frame to the CPU |
| `renderer` | The frame loop, tying the rest together |

Function pointers are kept per instance and per device. There is no global Vulkan
state that two renderers could disturb.

### One frame

1. Wait until the GPU has finished the frame before last. Two frames may be in
   flight.
2. If the output has no area, skip. If its size changed, wait for the GPU and
   rebuild it.
3. Acquire a swapchain image. Offscreen rendering has no such step.
4. Record any offscreen views, then the main picture: make the images drawable, clear colour and depth, draw each item and the interface, optionally copy out for a
   capture, make the image presentable.
5. Submit, then present.

A destroyed mesh stays in memory until the last frame that may use it has finished.

Depth is reversed: 1 at the near plane and 0 at infinity. With floating point this keeps
precision at a distance, and no far plane is needed.

Colours are linear in shaders. The render target is sRGB, so the GPU encodes them.

### Light

`mesh.frag` follows the material model of glTF 2.0: a GGX highlight and diffuse light, from
each light and from the sky, or from a plain sky and ground if there is none. The result is fitted to the
screen with the Khronos PBR Neutral tone mapper. Every object is lit by every light.

The tests compare this with physics. The most useful one is the "white furnace": a white
object in even light must be invisible, whatever its roughness.

### Materials made of nodes

`lighting.glsl` calculates the light on a `Surface`, wherever that comes from: `mesh.frag` fills it from
the textures of a model, and `material.glsl` from the code of a graph.

`engine/material` knows nothing about GPUs. `Graph` has the nodes, `make_program()` turns it into GLSL,
a list of pictures and a list of numbers. Each number that somebody can change is an entry of that
list and not a part of the code. So only the list changes while a slider is dragged, and the
shader stays. Only other connections need a new one, which takes some hundredths of a second.
`MaterialCache` loads files and pictures and lets materials with the same code share a shader.

Bones are entities, so the hierarchy, the handles, the timeline and undo work with them. `skin` of an
object names its bones, where they are at rest, and the weights of its points. In each frame,
`scene::pose_of` says how far each bone has moved from there. A compute shader (`skin.comp`) bends the
vertices into a buffer before anything is drawn, so shadows and all materials work without knowing
about bones. Every bent object has buffers of its own. `geometry::bend` does the same on the CPU, for
clicks and outlines, and a test compares the two.

The settings of a material become `#define`s, and `ray::ShaderOptions` for what the pipeline has to
know. Ordinary pixels go first. Then things that are see-through follow, sorted from far to near.
If one of them bends or tints what is behind it, the pass is interrupted once: the picture so far is
copied with smaller, blurred versions of it, and `material.glsl` reads from that copy. A material
that moves the surface brings its own vertex shaders, for the picture and for shadows.

A wrong graph still gives code that works, and a list of what is wrong with which node.

### Water

`scene::waves_of` turns the settings of water and a time into 24 waves. `scene::water_at` gives the height,
slope and speed of the surface at a place, which `ScenePlayer` uses to let things float. `water.vert` does the same for
the picture, and a test compares both. Its grid has small cells near the camera and large ones far away.
`RippleField` in `modules/scene_physics` simulates ripples, and `SceneRenderer::ripples` hands them to Ray.
`water.frag` mixes a copy of the picture, bent and coloured by the way through the water, with the sky
and a mirror image. `underwater.frag` covers the picture when the camera is in the water.

### Nex particles

An emitter is a list of modules (`scene/particles.hpp`). `SceneRenderer` turns them into operations,
curves into tables and formulas into steps for a small calculator (`formula.hpp`), which the CPU can run
as well, to test them. `schedule()` says which particles could be alive. The compute shader
`particles.comp` then works out where each is, by going through its life from the beginning, and
writes the result into a buffer. `particle.vert` makes small pictures and trails out of that. There is no
state from frame to frame, see ADR-0049.

The colour is multiplied with the opacity before blending, so one emitter can do anything between
covering (smoke) and adding light (fire). Emitters are sorted by distance, the particles within one
are not.

An effect is an entity with emitters below it. Its file is a scene with one such entity (`effects.hpp`),
so everything that reads, writes and checks scenes works for effects too. `EffectCache` loads those that
scenes refer to. In Studio, an open effect is a `Document` like the scene. The panels work on whichever
of both is shown (`Studio::edited_document()`).

Studio draws the pictures of templates and emitters with the ordinary renderer (`effect_previews.hpp`), each
at its best moment. At most three new ones are drawn per frame, and only the one under the mouse or
selected moves.

### Files of a project

`FilesPanel` only says what should happen to files. Studio does it, because open ones may be concerned.
`project/file_actions.hpp` moves, copies and deletes files together with the records of their IDs, and
finds out which files use another one.

### Sky, clouds, fog and shadows

Before a picture is drawn, `Environment` prepares up to three images for it:

1. **Sky**, 256 x 128: the light of the air in every direction, after Hillaire (2020), with an
   estimate for light that is scattered more than once. Its smaller copies are the reflections
   and the light from all around for objects.
2. **Clouds**, as fine as `Clouds::detail` says and at most 1920 x 1080 pixels: a
   walk through a layer of 3D noise, after Schneider (2015). A compute shader makes the noise
   once.
3. **Shadows**, 4096 x 4096: four parts that get larger with distance. They move in whole
   pixels, so edges do not shimmer. Objects that cannot reach a part are left out.

Shadow edges are the average of 4 x 4 looks into the picture, each blended between four of its
pixels. That is soft without grain. Shadows of clouds on the ground are calculated for each
point, from the same noise.

Textures from `create_render_texture()` can have smooth edges: four samples for each pixel, whose
average ends up in the texture (MSAA). Studio also draws at twice the size for its best quality,
which smooths everything else, such as shadows and highlights.

Sky and clouds are kept as long as nothing they depend on changes. All pictures share these
images one after the other. Software GPUs get smaller ones for clouds and shadows. Stars, sun,
moon and the mixing of clouds and fog happen in `sky.frag`, at full size.

Strengths follow one rule: light of strength 1 makes a white surface white. The sun counts
above the air, and `light_through_air()` gives what is left of it. `atmosphere.cpp` and
`atmosphere.frag` calculate the same air and must be changed together.

## Animation

`AnimationComponent` has the keys of an entity, and `sample()` gives its transform at a time.
Animation overwrites the transform of the entity in the scene, so drawing, picking and the
handles need to know nothing about it.

In Studio, `Document` has the playhead. After every change, undo and move of the playhead it
puts animated entities where they belong. Files always contain the scene at time 0, so the
playhead never causes a change. Preview is only a moving playhead.

## Playing

`ScenePlayer` works on a copy of the scene, so there is nothing to restore afterwards. It
always simulates in steps of 1/60 s. In each, animations go first, and take solid entities
along as driven bodies. For pictures in between, it shows moving things between
their last two places, which is up to one step behind.

An entity with a body is solid in the form of its shape and model. A box or a sphere stays
one if its scale allows it, everything else becomes a convex hull. Fixed models use their
exact triangles, moving ones one hull for each part.

Jolt is built without instructions that older computers lack, and in its mode for equal
results everywhere. A test compares the end of a messy pile-up with a stored number, to the
last bit.

## Studio

| Part | Responsibility |
| --- | --- |
| `Document` | The open scene, the selection, undo and redo, unsaved changes. No interface. |
| `commands` | Each kind of change, with how to apply and revert it |
| `keyframes` | Moving, easing and removing keys, as pure functions |
| `Gizmo` | The handles for moving, rotating and scaling, as pure math. No interface. |
| `Recovery` | Copies of unsaved scenes, and finding those that a crash left behind |
| `Settings` | What Studio remembers about its user |
| `StartScreen` | New, open and recent projects |
| `ImGuiLayer` | Connects Dear ImGui to Ray and to the platform layer |
| `panels/` | One class per panel |
| `ui/` | Colours, fonts, symbols and the pieces that all panels share |
| `FileBrowser` | The open and save dialogs |
| `Studio` | Menu, shortcuts, layout and dialogs; ties the rest together |

Panels read the scene and change it only through `Document`, so every change can be undone.
Changes of one kind to one entity during a mouse drag become a single step.

`Studio` gets events and returns what to draw. It does not need a window, so tests run the
whole editor and press keys. The code uses neither Vulkan nor GLFW, and
`tools/check_architecture.py` makes sure of that.
