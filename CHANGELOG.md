# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/).

## Unreleased (working towards Foundation 0.1)

### Added

- Build system for Windows and Linux, with pinned and hash-checked dependencies.
- Core library: logging with console, file and memory sinks; `Result` and `Error`;
  PNG output.
- Window layer: windows, resizing, and close and key events.
- NEXFORGE Ray: Vulkan 1.3 device selection, swapchain, frame loop, offscreen
  rendering, frame capture, and the first triangle.
- `nexforge_triangle` example.
- Unit, GPU and window tests, and an architecture check.
