# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/).

## Unreleased (working towards Foundation 0.1)

### Added

- Nex particles are made of modules, as in Niagara of Unreal Engine: 35 kinds in four groups, which can be
  added, switched off, sorted and duplicated. Values are constant, random, curves, gradients or formulas. New are
  vortices, swirls, wind, attraction, bouncing, trails, shapes to begin in, and emitters that begin at the
  particles of others. Templates for fireworks, a tornado and a portal. Scene format 13.
- Effects are files that open in their own tab, are saved by themselves, and are used by any number of
  scenes, which follow when they change.
- Studio: the Project panel makes folders, materials, effects and scenes, and renames, duplicates, moves and
  deletes files. Scenes still find them. Deleted files go to a folder from which they can be taken back.
- Smoke that begins on the ground rises at once.
- Water: pools, lakes and an endless sea in the Create menu, with settings for waves, colour, clarity and
  foam. It bends and colours what is in it, mirrors the sky and what is in the picture, and can be seen
  from below. Scene format 12.
- While playing, things float, sink, drift with the waves and make ripples. The inspector says whether
  an object floats, and works out its mass from what it is made of.
- An example project, `examples/projects/harbour`.
- Studio: a tab for rigging. Ready-made skeletons for people, animals and chains that fit the object,
  joints to drag, copying from left to right, automatic weights, posing with keys on the timeline, and
  a brush that paints weights, also on both sides. Works with shapes and imported models.
- Bones bend meshes on the GPU, with their shadows and materials. Scene format 11.
- Materials: the blend modes Opaque, Masked, Translucent, Additive, Modulate and Alpha composite; the
  shading models Default lit, Unlit, Subsurface, Skin, Clear coat, Two sided foliage, Cloth and Thin
  translucent; refraction; 17 inputs of the last node, which are grey while they do nothing; whole
  pictures as inputs; edges and mip modes of pictures; about 35 more nodes; five templates; nodes
  that can be folded; a search field for the details. Material format 2.
- Studio: a tab for materials made of connected nodes, with a live preview, more than 50 kinds of nodes,
  pictures from the project, eight templates, comments, automatic arranging and undo. Materials are
  files that objects share, and are dragged onto shapes and models. Scene format 10.
- Balls have texture coordinates, so that pictures fit on them.
- Studio: particle effects of one's own. Build them from emitters in the new Emitters panel, switch
  parts off, use PNG and JPEG pictures and sheets of drawings, let particles spin, and keep the result
  as a template in the project. All effects show rendered pictures that move under the mouse, and can
  be dragged into the viewport.
- Scene format 9, with these settings, and `.nfeffect` files.
- The Nex Particle System, with nine ready-made effects: fire, explosion, smoke, sparks, fountain,
  rain, snow, magic and fireflies. Scene format 8.
- Studio: tabs for scene, modeling, animation, effects and game, each with its own panels; a larger
  viewport, with the hierarchy above the inspector at the right; new colours; the frames per second
  and other numbers in the corner of the viewport; an anvil as the logo. The panel layout starts
  afresh. The Files panel is called Project now.
- Studio: a Performance panel (F8) that shows where the time of each frame goes, and a speed test
  for all picture qualities. Its result can be copied as text.
- Equal shapes are drawn together and unseen ones not at all, which makes large scenes much faster.
- The sky is no longer painted again whenever the camera turns.
- Modeling in Studio: select and change points, edges and faces of shapes, with extrude, inset,
  bevel, loop cut, subdivide, fill, merge, dissolve and delete; exact numbers; smooth surfaces by
  rounding. Cylinders, cones and rings.
- Scene format 7, with modeled shapes.
- Builds with Visual Studio 2022.
- Studio: three qualities for the picture, with smooth edges, and up to 4K for a full HD view.
- Shadows have even, soft edges without grain. Clouds are painted finer, and can throw shadows.
- Scene format 6, with shadows of clouds.
- Every new scene has a sky with a sun, a moon, stars, volumetric clouds and fog. Studio has a
  slider for the time of day, a ready-made day and night, and a button to hide the sky.
- Shadows of the sun and the moon. Lights in older scenes throw them too.
- Scene format 5, with sky, clouds, fog, moon and shadows.
- Build system for Windows and Linux, with pinned and hash-checked dependencies.
- Core library: logging with console, file and memory sinks; `Result` and `Error`;
  PNG output.
- Window layer: windows, resizing, and close and key events.
- Math library, handles that detect use after destruction, and generators for cubes,
  spheres and planes.
- Animation: keys for position, rotation and scale, with easing. Animated solid objects push
  others while playing.
- Studio: a timeline with preview, and ready-made animations.
- Studio: a new look with symbols, cards in the inspector, tiles in the files panel, search in
  the hierarchy, a status bar and a new start screen. The panel layout starts afresh.
- Scene format 4, with animations and the length of the timeline.
- `examples/projects/lift`.
- Physics with Jolt: fixed and moving objects with mass, friction and bounce. The result is
  the same on every computer.
- Studio: Play, Pause, Step and Stop; the keys of the tools are shown on their buttons.
- Scene format 3, with physics.
- `examples/projects/tower`.
- Import of glTF 2.0 models (GLB) with textures. Imported files have permanent IDs, so they
  can be moved and renamed.
- NEXFORGE Ray: metallic-roughness materials, normal maps, mipmaps, directional and point
  lights, and tone mapping.
- Studio: importing models and dragging them into the scene, lights, and materials of shapes.
- Scene format 2, with materials, lights and models. Format 1 can still be read.
- Studio: projects with a start screen, recent projects and a files panel; recovery of
  unsaved changes after a crash; moving the camera with W, A, S, D, Q and E.
- Studio: selecting by clicking, several objects at once, an outline around the selection,
  a ground grid, and tools to move, rotate and scale with the mouse, with snapping.
- NEXFORGE Studio: viewport, hierarchy, inspector and console panels, undo and redo, and
  opening and saving scenes.
- Ray can draw into textures and draw user interfaces.
- Keyboard, text, clipboard and cursor support in the platform layer.
- Mouse input and an orbit camera.
- Scenes: entities with permanent IDs, names, transforms and shapes in a hierarchy, saved
  as versioned text files.
- NEXFORGE Ray: meshes with per-object transform and colour, reversed-Z depth buffer,
  back-face culling, a fixed preview light.
- NEXFORGE Ray: Vulkan 1.3 device selection, swapchain, frame loop, offscreen
  rendering and frame capture.
- `nexforge_triangle` and `nexforge_shapes` examples.
- Unit, GPU and window tests, and an architecture check.
