# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/).

## Unreleased (working towards Foundation 0.1)

### Added

- Build system for Windows and Linux, with pinned and hash-checked dependencies.
- Core library: logging with console, file and memory sinks; `Result` and `Error`;
  PNG output.
- Window layer: windows, resizing, and close and key events.
- Math library, handles that detect use after destruction, and generators for cubes,
  spheres and planes.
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
