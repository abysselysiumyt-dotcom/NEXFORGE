# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, and record the GPU (`check_gpu.bat` or
   `nexforge_shapes --list-gpus`) in [BUILD_STATUS.md](BUILD_STATUS.md).
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Step 4 also has an acceptance test that needs people: somebody who has never seen NEXFORGE
builds a scene of ten objects, saves it and opens it again, without help. Note where they
hesitate.

## Next: Foundation 0.1, step 5 (working in the viewport)

Each item is one pull request with its tests.

1. **Selecting by clicking.** Rays against bounding boxes first, then triangles, on the CPU.
   *Test:* known rays; the nearest object wins; mirrored and flattened objects work.
2. **Showing the selection** with an outline, and a **ground grid** with axes.
3. **Move tool** along axes and planes, in world or local directions.
   *Test:* dragging an axis changes only that coordinate, from any camera angle.
4. **Rotate and scale tools**, with W, E and R to switch.
5. **Snapping** to steps while Ctrl is held.
6. **Selecting several objects** and changing them together. `Document` needs a selection of
   many and commands that group others.

Step 5 is done when a scene can be arranged without typing a number.

Then comes step 6: projects.
