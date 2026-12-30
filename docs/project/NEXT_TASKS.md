# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, and record the GPU (`check_gpu.bat` or
   `nexforge_shapes --list-gpus`) in [BUILD_STATUS.md](BUILD_STATUS.md). **Step 11 needs this:**
   its speed test is about real GPUs.
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run. A release needs both.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Two acceptance tests need people. Somebody who has never seen NEXFORGE builds a scene of ten
objects, saves it and opens it again, without help (step 4), and arranges it without typing a
number (step 5). Note where they hesitate.

## Next: Foundation 0.1, step 11 (profiling, stability, release)

1. **Profiling view** in Studio: time per frame for the CPU and the GPU (timestamp queries),
   split into parts; draw calls, triangles and memory.
2. **Speed of the sky:** measure clouds and shadows on an integrated GPU first. If they are too
   slow, paint clouds over several frames, and add a setting for quality.
3. **Speed of objects:** acceptance test 5, 1,000 cubes above 60 frames per second on an integrated GPU.
   Do not calculate world positions again for things that did not move, leave out what is not
   visible, and draw equal meshes together. Measure first.
4. **Endurance:** acceptance test 6, one hour of scripted use without a crash, validation
   message or growing memory.
5. **Acceptance test 2:** compare a Khronos sample model with a reference automatically. Needs
   a picture of the surroundings (environment map).
6. **Release 0.1:** packages for Windows and Linux made by CI, release notes, and a check of
   all licences.

## Ideas that are close at hand

- Animate colours, lights and glow. Copy and paste keys. Import animations from glTF.
- Let clouds throw shadows on the ground, and animate clouds and fog.
- Anti-aliasing. Edges against the bright sky show that it is missing.
- Show colliders in the viewport.
