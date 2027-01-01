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

## Next: what the founder asked for on 2026-12-31

One after the other, each finished and tested before the next. A tab appears in Studio when its
work can really be done.

Done: tabs, the new look, Nex particles, and effects of one's own with templates, and
materials made of nodes, also with
the blend modes, shading models and inputs of Unreal. Bones as entities, skinning on the GPU,
ready-made skeletons, automatic weights and weight painting. Water with waves, floating things and ripples.
Particles made of modules, effects as files, and making and sorting files in the Project panel.

1. **Liquid.** A small simulated volume that is poured, splashes and fills things, next to the water
   surfaces that exist already. First a prototype with a few thousand particles, to measure it.
2. **Characters from files.** Skeletons, weights and animations from glTF, so that animated characters
   can be used. Done when an animated Khronos sample model matches a reference.
3. **Easier posing.** Inverse kinematics, and keeping and mirroring poses.

## Afterwards: Foundation 0.1, step 12 (profiling, stability, release)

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
- Water: rivers that flow, drops that fly up when something falls in, a shore that slows waves down,
  and boats that are driven.
- Materials: settings of a material that each object can change (instances), and nodes that somebody
  puts together from others.
- Particles: three-dimensional shapes as particles, lights that move with them, collisions with objects,
  settings that a scene can change for its copy of an effect (user parameters), modules made by users.
- Project panel: pictures of scenes and models, favourites, and bringing back deleted files.
- Show colliders in the viewport.
