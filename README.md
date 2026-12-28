# NEXFORGE

**Create without limits. Build without boundaries.**

NEXFORGE is an open-source game engine and 3D creation platform, developed in
India for developers everywhere. The long-term goal is one application in which
you can model, texture, animate, simulate, program, render and publish.

> **Status: very early.** NEXFORGE opens a window and draws a scene of simple shapes
> with Vulkan, loaded from a text file. There is no editor and no asset import yet. You cannot make
> a game with it today. [Project status](docs/project/PROJECT_STATUS.md) lists
> exactly what works.

![A cube, a sphere and a plane](docs/images/shapes.png)

## Build and run

You need a C++20 compiler, CMake 3.25 or newer, Git, and a GPU with a Vulkan 1.3
driver. The Vulkan SDK is optional. Everything used is free.

**Windows** (Visual Studio 2022 with "Desktop development with C++"), in the
"x64 Native Tools Command Prompt":

```
cmake --preset vs2022
cmake --build --preset vs2022-debug
build\vs2022\bin\Debug\nexforge_shapes.exe
```

**Linux** (Ubuntu 24.04; [other systems](docs/building.md)):

```sh
sudo apt install build-essential cmake ninja-build git glslang-tools \
  libwayland-dev libxkbcommon-dev wayland-protocols \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
cmake --preset debug
cmake --build --preset debug
./build/debug/bin/nexforge_shapes
```

Run the tests with `ctest --preset debug` (or `vs2022-debug`).

Drag with the left mouse button to orbit and with the right one to pan. The wheel
zooms. Name a [scene file](docs/scene-format.md) to open it instead of the default. If it does not start, `nexforge_shapes --list-gpus` says which GPUs were found
and why any of them cannot be used.

## Where things are

| Folder | Contents |
| --- | --- |
| `engine/core` | Logging, errors, math, images. Standard library only. |
| `engine/geometry` | Mesh data and shape generators |
| `engine/scene` | Entities, hierarchy, scene files, cameras |
| `engine/platform` | Windows and input |
| `modules/ray` | NEXFORGE Ray, the renderer |
| `modules/scene_renderer` | Draws a scene with Ray |
| `editor` | NEXFORGE Studio. Not started. |
| `examples` | Small programs that use the engine |
| `tests` | Unit, GPU and window tests |
| `docs` | [Architecture](docs/architecture.md), [roadmap](docs/roadmap.md), [building](docs/building.md), [scene files](docs/scene-format.md) |

## Contributing

Contributions are welcome, including your first one. Start with
[CONTRIBUTING.md](CONTRIBUTING.md) and the
[starter issues](docs/project/STARTER_ISSUES.md).

## Licence

Apache License 2.0, see [LICENSE](LICENSE). Dependencies keep their own licences,
listed in [third_party/DEPENDENCIES.md](third_party/DEPENDENCIES.md).
