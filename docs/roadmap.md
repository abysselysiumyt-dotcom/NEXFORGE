# Roadmap

Milestones are built in order. One is finished when every acceptance test passes on
Windows and Linux. There are no dates, because the project depends on volunteer time.

Only 0.1 is planned in detail. Later milestones get detailed tests when the one
before them is nearly done, since we will know more by then.

## Foundation 0.1: core, viewport and editor

A reliable small prototype.

| Step | Contents | State |
| --- | --- | --- |
| 1 | Build system, logging, errors, window, Vulkan, triangle | Done |
| 2 | Vertex and index buffers, depth, meshes, camera, transforms | Done |
| 3 | Entities with stable IDs, scene hierarchy, serialization | Done |
| 4 | Studio shell: viewport, hierarchy, inspector, console (Dear ImGui) | Done |
| 5 | Selection, move, rotate and scale tools | Done |
| 6 | Create, save and open projects | Done |
| 7 | GLB/glTF import, textures, basic PBR, directional and point lights | Done |
| 8 | Jolt Physics through an adapter, isolated Play and Stop | Done |
| 9 | Timeline for objects, new look of Studio | Done |
| 10 | Sky with sun, moon, volumetric clouds and fog, shadows | Done |
| 11 | Modeling: points, edges and faces of shapes | Done |
| 12 | Profiling, particles, new look, then stability and release | **Under way** |

Acceptance tests for 0.1:

1. Creating a scene with a cube, a sphere and a plane, saving it, restarting and
   opening it gives an identical scene.
2. A Khronos sample model imported from GLB matches a reference image within an
   agreed tolerance.
3. A cube falls onto a plane in Play mode. After Stop, the scene is byte-for-byte
   what it was before Play.
4. Every edit in the inspector and with the tools can be undone and redone.
5. A scene with 1,000 cubes stays above 60 frames per second at 1920x1080 on a
   reference integrated GPU, to be named before the milestone closes.
6. The editor runs for one hour of scripted use without a crash, a validation
   message or growing memory use.

## Later milestones

| Milestone | Main result | It is done when, for example |
| --- | --- | --- |
| 0.2 Assets and materials | Asset database (SQLite), material editing | Moving a source file does not break references to it |
| 0.3 Modeling and sculpting | Mesh editing, UVs | A simple prop can be modelled and unwrapped without another program |
| 0.4 Animation | Skeletons, skinning, animations from glTF, curves | An animated glTF character matches a reference player |
| 0.5 Advanced rendering | Render graph, shadows, ray tracing, path tracing | The path tracer converges to published reference images |
| 0.6 Advanced physics | Joints, vehicles, destruction | A recorded simulation replays identically on the same machine |
| 0.7 Gameplay | Scripting, visual scripting | A small complete game is made without writing C++ |
| 0.8 Worlds | Terrain, procedural tools, optional AI helpers | Everything works with no network and no paid service |
| 0.9 Beta | Stability, packaging, documentation | An outside team ships a small project with it |
| 1.0 | Public release | Projects made with 1.0 open in every later 1.x |

This is a very large plan for a project without funding. Mature engines took teams
of people many years. Expect the order to stay and the scope to be cut.
