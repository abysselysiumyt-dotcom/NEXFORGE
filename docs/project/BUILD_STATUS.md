# Build status

Last updated: 2027-01-01. Add a row when you test another configuration. Do not remove
"not tested" rows until someone has tested them.

## Tested

All with warnings as errors. "All" means the unit (256 cases), GPU (120), window (4) and
architecture tests.

| Configuration | GPU | Tests | Validation layer |
| --- | --- | --- | --- |
| Ubuntu 24.04, GCC 13.3, debug | llvmpipe (software), Mesa 25.2.8 | All pass | Active, silent |
| Ubuntu 24.04, Clang 18.1, release | llvmpipe | All pass | Active, silent |
| Ubuntu 24.04, GCC 13.3, address and undefined-behaviour sanitizers | llvmpipe | All pass | Active, silent |
| Ubuntu 24.04, no shader compiler installed (glslang built from source) | llvmpipe | All passed at step 1, not repeated since | Active, silent |
| GitHub Actions, Ubuntu 24.04: GCC debug, Clang release, sanitizers | llvmpipe | All pass since 2026-12-30 | Active, silent |
| GitHub Actions, Windows, Visual Studio 2022 (MSVC 19.44), debug | None | Unit and architecture pass since 2026-12-30. GPU and window tests are skipped, since there is no Vulkan driver | Not available |
| Windows x64 program made with MinGW-w64 GCC 13, run in Wine 9.0 | llvmpipe | Unit, GPU and window pass | Not available |

The Windows and Linux programs produced identical pixels at 1280x720. Mouse control was tested
on Linux with simulated input. Windows were shown
on a virtual X11 display (Xvfb), not a real desktop.

Studio was also operated by hand-written scripts with a simulated mouse and keyboard, on
Linux and as a Windows program in Wine.

A project made with the Windows program opened unchanged on Linux and the other way round.
Studio was ended with `kill -9` during work, and offered the unsaved scene at the next start.

The loader read nine Khronos sample models. More than 250,000 damaged versions of them were
read under the sanitizers without a fault. Their pictures were compared with those of Khronos
by eye only: shapes, textures and materials agree, reflections are plainer.

One physics step takes 1.5 ms on average and 3 ms at worst for a pile of 1,000 boxes, and 15
and 31 ms for 3,000 (Clang release build, one thread of a cloud server). There are 16.7 ms
for each step. All builds, also the Windows one, give the same result to the last bit.

The CPU's part of a frame in Studio, while the camera turns (Clang release build, 2 cores of a
cloud server): 2 ms for a new project, 2.4 ms with 1,000 cubes and 4.6 ms with 5,000. 2.9 ms with
160,000 particles from 8 emitters.

One step of `examples/projects/harbour` takes 0.45 ms with its sea and 0.01 ms without. Nearly all of it is
the simulation of ripples (Clang release build, one thread of a cloud server).

The GPU's part was only measured with a software GPU, which says nothing about real ones.

## Not tested

| Configuration | Why |
| --- | --- |
| Studio on a real PC | The step 3 build was reported to work on a Windows PC on 2026-12-28. The GPU model is not recorded. Studio is newer than that. |
| Programs built with Visual Studio, drawing on a GPU | The build works and unit tests pass, but nobody has started Studio from it |
| Wayland | None available in this session |

## Reproducing this

```sh
export NEXFORGE_TEST_NO_SKIP=1
cmake --preset debug && cmake --build --preset debug
xvfb-run -a ctest --preset debug
```

[docs/building.md](../building.md) lists the packages.
