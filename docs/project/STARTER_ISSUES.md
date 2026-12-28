# Starter issues

Small, independent tasks for a first contribution. Maintainers: copy each one into a
GitHub issue with the label `good first issue`, and remove it here when it is done.

## 1. Report how NEXFORGE runs on your computer

No programming needed. Build NEXFORGE, run `nexforge_shapes --list-gpus` and
`nexforge_shapes --verbose`, resize and minimise the window, and add a row to the
table in `docs/project/BUILD_STATUS.md`.

## 2. Accept any file name on the Windows command line

`--capture` fails for names outside the system code page, such as Hindi names on an
English system. Use `platform::command_line()` and
`platform::path_from_utf8()`, as Studio does.

*Files:* `examples/common/example_app.cpp`. *Done when:* `--capture परीक्षण.png` works on
Windows.

## 3. Keep drawing while the window is resized on Windows

Windows blocks the event loop during a drag. GLFW calls the refresh callback during it.
Pass that on as a new event or callback, and draw from it.

*Files:* `engine/platform`, `examples/common/example_app.cpp`.

## 4. Show minimum, average and maximum frame time

The example reports only an average. Collect the time of each frame and add the slowest
and the 99th percentile. Put the calculation in a small tested class in `engine/core`,
since the profiler will need it.

## 5. Name Vulkan objects

Debugging tools show names set with `vkSetDebugUtilsObjectNameEXT`. Add a helper and
name every object NEXFORGE creates. It should do nothing when validation is off.

*Files:* `modules/ray/src/vulkan`. *Done when:* a RenderDoc capture shows the names.

## 6. Test another Linux distribution

Build on Fedora, Arch or Debian and add the package names to `docs/building.md`.

## 7. Add a cylinder and a cone

*Files:* `engine/geometry/src/primitives.cpp`. *Done when:* both pass the same checks as
the cube and sphere in `tests/unit/test_geometry.cpp` (closed, facing outwards, right
volume), and the shapes example shows them.
