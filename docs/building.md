# Building NEXFORGE

The first configure downloads about 10 MB of source code. After that you can work
offline.

## Windows

Install [Visual Studio 2022 Community](https://visualstudio.microsoft.com/) with
the "Desktop development with C++" workload. It includes CMake and Git support.
Then, from the "x64 Native Tools Command Prompt for VS 2022":

```
cmake --preset vs2022
cmake --build --preset vs2022-debug
ctest --preset vs2022-debug
build\vs2022\bin\Debug\nexforge_studio.exe
```

You can also open the folder in Visual Studio and pick the preset there.

## Linux

You need GCC 13 or Clang 17 with libstdc++ 13, or newer.

Ubuntu 24.04:

```sh
sudo apt install build-essential cmake ninja-build git glslang-tools \
  libwayland-dev libxkbcommon-dev wayland-protocols \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
```

Only Ubuntu 24.04 is tested. Other distributions have the same packages under
similar names. If CMake is too old, `pip install cmake` gives you a current one.

## Options

| Option | Default | Meaning |
| --- | --- | --- |
| `NEXFORGE_BUILD_TESTS` | `ON` | Build the tests |
| `NEXFORGE_BUILD_EXAMPLES` | `ON` | Build the examples |
| `NEXFORGE_BUILD_EDITOR` | `ON` | Build NEXFORGE Studio |
| `NEXFORGE_WARNINGS_AS_ERRORS` | `OFF`, but `ON` in all presets | Stop on compiler warnings |
| `NEXFORGE_SANITIZE` | empty | For example `address,undefined`; the `asan` preset sets it |

## Shader compiler

Shaders are compiled with glslang. If you have the Vulkan SDK or a `glslang-tools`
package, CMake uses that. If not, it also builds the program of glslang, which adds about
two minutes to the first build on two CPU cores.

## Vulkan validation

The validation layer reports incorrect use of Vulkan. Please have it when you work
on the renderer. It comes with the free [Vulkan SDK](https://vulkan.lunarg.com/),
or `sudo apt install vulkan-validationlayers`.

Debug builds use it when it is installed. Release builds need `--validation on`.

## Working without a GPU

Mesa's software renderer is slow but correct, and it is what the CI uses:

```sh
sudo apt install mesa-vulkan-drivers xvfb
xvfb-run -a ctest --preset debug
```

## Tests

| Test | Needs |
| --- | --- |
| `unit` | Nothing |
| `gpu` | A Vulkan 1.3 device |
| `window` | A Vulkan 1.3 device and a desktop |
| `architecture` | Python 3 |

Tests that cannot run are reported as "Skipped". Set `NEXFORGE_TEST_NO_SKIP=1` to
make that a failure and to require the validation layer.

## Building Windows programs on Linux

```sh
sudo apt install g++-mingw-w64-x86-64-posix glslang-tools
cmake --preset mingw-cross && cmake --build --preset mingw-cross
```
