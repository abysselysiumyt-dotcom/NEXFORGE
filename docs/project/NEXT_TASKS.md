# Next tasks

## Before the editor

Only the founder can do these:

1. Run `nexforge_shapes` on a real GPU and record the result in
   [BUILD_STATUS.md](BUILD_STATUS.md). So far only a software GPU has been used.
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Next: Foundation 0.1, step 4 (NEXFORGE Studio, first window)

In `editor/`, with Dear ImGui (docking branch, MIT). Each item is one pull request.

1. **Drawing the interface.** Ray needs a way for the editor to add its own drawing after
   the scene, without exposing Vulkan in public headers. Record it as ADR-0015.
   *Test:* validation stays silent while the window is resized.
2. **Viewport panel.** Ray draws the scene into an image that the interface shows.
   *Test:* the image equals an offscreen capture of the same size.
3. **Layout.** Menu, hierarchy on the left, inspector on the right, console at the bottom.
   Panels can be moved, and the layout is remembered.
4. **Commands with undo**, before any panel can change something. Every change to a scene
   goes through a command.
   *Test:* random commands, all undone, give the identical scene file; so does redo.
5. **Hierarchy panel:** select, rename, create, delete, drag to another parent.
6. **Inspector panel:** name, transform (rotation in degrees), shape, colour.
7. **Console panel** that shows the log with filters, using `MemorySink`.
8. **New, open, save, save as**, with a question before unsaved changes are lost.

Step 4 is done when somebody who has never seen NEXFORGE can build a scene of ten objects,
save it, and open it again, without help.
