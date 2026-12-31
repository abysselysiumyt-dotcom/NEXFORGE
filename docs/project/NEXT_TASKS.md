# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, press F8, run the speed test and send the copied text. **Step 12 needs
   this.** Record it in [BUILD_STATUS.md](BUILD_STATUS.md).
2. The repository is public since 2026-12-30. Switch on private vulnerability reporting, and
   add a contact address to the Code of Conduct before inviting contributors.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Two acceptance tests need people. Somebody who has never seen NEXFORGE builds a scene of ten
objects, saves it and opens it again, without help (step 4), and arranges it without typing a
number (step 5). Note where they hesitate.

## Next: Foundation 0.1, step 12 (profiling, stability, release)

1. ~~Profiling view~~, done: the Performance panel (F8) with its speed test.
2. **Speed of the picture on real GPUs:** wait for the text of a speed test from the founder, and
   improve what takes the most time there. If it is the clouds, paint them over several frames.
3. **Speed of objects:** the CPU part is done. Acceptance test 5, 1,000 cubes above 60 frames per
   second on an integrated GPU, still has to be run on one.
4. **Endurance:** acceptance test 6, one hour of scripted use without a crash, validation
   message or growing memory.
5. **Acceptance test 2:** compare a Khronos sample model with a reference automatically. Needs
   a picture of the surroundings (environment map).
6. **Release 0.1:** packages for Windows and Linux made by CI, release notes, and a check of
   all licences.

## Ideas that are close at hand

- Modeling: round bevels, a knife, a mirror, combining shapes, export to GLB, and turning imported
  models into shapes.
- Animate colours, lights and glow. Copy and paste keys. Import animations from glTF.
- Animate clouds and fog.
- Show colliders in the viewport.
