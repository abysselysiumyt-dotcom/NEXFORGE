# Next tasks

## Before the editor

Only the founder can do these:

1. Run `nexforge_shapes` on a real GPU and record the result in
   [BUILD_STATUS.md](BUILD_STATUS.md). So far only a software GPU has been used.
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Next: Foundation 0.1, step 3 (scene)

In this order, all in `engine/scene`. Each item is one pull request with its tests.

1. **Decide how entities are stored** and record it as ADR-0013: EnTT (MIT) or our own.
   Also decide the file format for scenes: a readable text format that merges well in Git.
2. **Entities with stable IDs.** An ID that stays the same when a scene is saved, loaded
   or moved to another computer, separate from the fast handle used in memory.
   *Test:* IDs survive a round trip and never repeat in a million creations.
3. **Components:** name, transform (position, rotation, scale), mesh, colour. This needs
   quaternions in `math.hpp`.
4. **Hierarchy.** Parents and children; world transforms; moving a child to another
   parent.
   *Test:* an entity cannot become its own ancestor; destroying a parent destroys its
   children; changing the parent can keep the world position.
5. **Saving and loading**, with a format version from the first day.
   *Test:* save, load and save again gives identical bytes; damaged files give an error
   that says where, and never a crash.
6. **Drawing a scene.** Turn entities into draw items, and make the shapes example load
   its scene from a file.
   *Test:* the picture is identical to today's.

Step 3 is done when the shapes example shows a scene from a file, on Windows and Linux.

Then comes step 4, the first Studio window with Dear ImGui.
