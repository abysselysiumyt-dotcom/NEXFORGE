# NEXFORGE

**Create without limits. Build without boundaries.**

NEXFORGE is an open-source game engine and 3D creation platform, developed in
India for developers everywhere. The long-term goal is one application in which
you can model, texture, animate, simulate, program, render and publish.

> **Status: very early.** NEXFORGE Studio can build scenes from shapes that you
> model yourself and imported glTF models, give them materials made of connected nodes, bend them with bones, light them under a sky with clouds, animate them on a
> timeline, add effects such as fire and rain, and play them with physics. There are no scripts yet. You cannot make a
> game with it today. [Project status](docs/project/PROJECT_STATUS.md) lists exactly
> what works.

![NEXFORGE Studio](docs/images/studio.png)

## Build and run

You need a C++20 compiler, CMake 3.25 or newer, Git, and a GPU with a Vulkan 1.3
driver. The Vulkan SDK is optional. Everything used is free.

**Windows** (Visual Studio 2022 with "Desktop development with C++"), in the
"x64 Native Tools Command Prompt":

```
cmake --preset vs2022
cmake --build --preset vs2022-debug
build\vs2022\bin\Debug\nexforge_studio.exe
```

**Linux** (Ubuntu 24.04; [other systems](docs/building.md)):

```sh
sudo apt install build-essential cmake ninja-build git glslang-tools \
  libwayland-dev libxkbcommon-dev wayland-protocols \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
cmake --preset debug
cmake --build --preset debug
./build/debug/bin/nexforge_studio
```

Run the tests with `ctest --preset debug` (or `vs2022-debug`).

In the viewport, move with W, A, S, D and look around by dragging with the right mouse
button. [All controls](editor/README.md). If it does not start,
`nexforge_shapes --list-gpus` says which GPUs were found
and why any of them cannot be used.

Open `examples/projects/tower`, `examples/projects/lift` or `examples/projects/harbour` as a project
and press F5 to see physics, animation and water.

If it is slow, press F8 and run the speed test. Its result is the best start for a bug report.

To try the import, make a model with `python3 examples/models/make_rocket.py rocket.glb`, or
export one from Blender as GLB. In Studio, create a project and choose Create > Import model.

## Where things are

| Folder | Contents |
| --- | --- |
| `engine/core` | Logging, errors, math, IDs, images |
| `engine/geometry` | Mesh data and shape generators |
| `engine/model` | Reads glTF models |
| `engine/project` | Project folders, paths inside them, and IDs of imported files |
| `engine/scene` | Entities, hierarchy, scene files, cameras |
| `engine/platform` | Windows, input, system folders |
| `modules/physics` | Falling and colliding, with Jolt Physics |
| `modules/ray` | NEXFORGE Ray, the renderer |
| `modules/scene_physics` | Plays a scene with physics |
| `modules/scene_renderer` | Draws a scene with Ray |
| `editor` | NEXFORGE Studio |
| `examples` | Small programs that use the engine |
| `tests` | Unit, GPU and window tests |
| `docs` | [Architecture](docs/architecture.md), [roadmap](docs/roadmap.md), [building](docs/building.md), [scene files](docs/scene-format.md), [particles](docs/nex-particles.md), [projects](docs/project-format.md) |

## Contributing

Contributions are welcome, including your first one. Start with
[CONTRIBUTING.md](CONTRIBUTING.md) and the
[starter issues](docs/project/STARTER_ISSUES.md).

## Licence

Apache License 2.0, see [LICENSE](LICENSE). Dependencies keep their own licences,
listed in [third_party/DEPENDENCIES.md](third_party/DEPENDENCIES.md).
