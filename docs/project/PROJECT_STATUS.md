# Project status

Last updated: 2026-12-28. Foundation 0.1, step 1 of 9 is done.

## What works

- Builds with pinned dependencies. The Vulkan SDK is not needed.
- Logging to console, file and memory. Errors with codes, messages and locations.
- Opens a window; handles resizing, closing and keys.
- Finds GPUs, explains why one is unsuitable, and picks the best one.
- Draws a triangle with Vulkan 1.3, in a window or offscreen.
- Saves a frame as PNG.
- Tests check the rendered pixels and fail on any Vulkan validation message.

[BUILD_STATUS.md](BUILD_STATUS.md) says what has been tested and what has not.

## What does not exist yet

Everything else. In particular: the editor, scenes, entities, meshes, camera,
textures, materials, lighting, asset import, physics, projects, profiling, scripting
and plugins. Of the core systems in the plan, only logging, error reporting and part
of the platform layer exist.

## Last session (2026-12-28)

First session. It created the repository and all of the above.

Two problems worth remembering:

- Synchronisation validation found that the barrier before presenting was not linked
  to the semaphore that presenting waits for. The picture looked right anyway. The
  barrier was fixed, and validation is now part of the tests.
- The leak checker blamed NEXFORGE for memory that the Vulkan driver keeps. The
  `asan` tests now keep drivers loaded, which removes the false report.
