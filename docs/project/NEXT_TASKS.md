# Next tasks

## Before new features

Only the founder can do these:

1. Run `nexforge_triangle` on a real GPU and record the result in
   [BUILD_STATUS.md](BUILD_STATUS.md). So far only a software GPU has been used.
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Next: Foundation 0.1, step 2 (meshes and camera)

In this order. Each item is one pull request with its tests.

1. **GPU memory.** Decide between Vulkan Memory Allocator (MIT) and our own allocator,
   and record it as ADR-0010. The current `Device::allocate` makes one allocation per
   resource, and drivers limit how many there can be.
2. **Vertex and index buffers.** Upload through a staging buffer. Move the triangle
   into a real vertex buffer.
   *Test:* the existing triangle tests pass unchanged.
3. **Math.** Choose GLM (MIT) or a small own library. Fix and write down the
   conventions: right-handed, Y up, metres, column vectors.
   *Test:* known values for transforms and projections, and inverse round trips.
4. **Depth buffer**, using reversed Z.
   *Test:* two overlapping quads give the same image in either draw order.
5. **Mesh handles.** A `Renderer` interface to create, draw and destroy meshes, with
   handles that detect use after destruction.
   *Test:* using a destroyed handle returns an error.
6. **Cube, sphere and plane generators.**
   *Test:* normals have length 1, triangles face outwards, the sphere is closed.
7. **Camera.** Orbit, pan and zoom. This needs mouse events in `platform`.
   *Test:* camera math without a window, and a reference image of a cube.

Step 2 is done when an example shows a cube, a sphere and a plane that you can orbit
around, with silent validation, on Windows and Linux.

Do not start the editor before this. A viewport with nothing to show cannot be tested.
