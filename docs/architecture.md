# Architecture

This describes what exists. Plans are in [roadmap.md](roadmap.md), and the reasons
behind choices are in [TECHNICAL_DECISIONS.md](project/TECHNICAL_DECISIONS.md).

## Layers

```
examples/        editor/ (not started)
     |                |
     v                v
modules/ray ----> engine/platform (interface only)
     |                |
     v                v
          engine/core
```

An arrow means "may use". Nothing may use something above it.

- **engine/core** uses the standard library only.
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

## Platform

`Platform` is the window system and `Window` is one window. Input arrives as a list
of events that the application takes once per frame. Both must be used from the main
thread, which operating systems require.

`VulkanSurfaceProvider` is the only link between windows and the renderer. It
passes Vulkan handles as plain integers and pointers, so neither side has to
include the other's headers.

## Ray

`Renderer` is the public class. Everything Vulkan is in `modules/ray/src/vulkan/`:

| File | Responsibility |
| --- | --- |
| `instance` | Loads Vulkan; routes and counts validation messages |
| `gpu_selection` | Which GPU to use, as a pure function |
| `device` | GPU inspection, logical device, memory allocation |
| `swapchain_policy` | Format, present mode, size and image count, as pure functions |
| `swapchain` | Window surface and swapchain |
| `frame_target` | Offscreen image and reading pixels back |
| `triangle_pass` | The triangle's pipeline |
| `renderer` | The frame loop, tying the rest together |

Function pointers are kept per instance and per device. There is no global Vulkan
state that two renderers could disturb.

### One frame

1. Wait until the GPU has finished the frame before last. Two frames may be in
   flight.
2. If the output has no area, skip. If its size changed, wait for the GPU and
   rebuild it.
3. Acquire a swapchain image. Offscreen rendering has no such step.
4. Record: make the image drawable, clear, draw, optionally copy out for a
   capture, make the image presentable.
5. Submit, then present.

Colours are linear in shaders. The render target is sRGB, so the GPU encodes them.
