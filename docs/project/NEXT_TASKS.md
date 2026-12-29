# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, import a model, and record the GPU (`check_gpu.bat` or
   `nexforge_shapes --list-gpus`) in [BUILD_STATUS.md](BUILD_STATUS.md).
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Two acceptance tests need people. Somebody who has never seen NEXFORGE builds a scene of ten
objects, saves it and opens it again, without help (step 4), and arranges it without typing a
number (step 5). Note where they hesitate.

## Next: Foundation 0.1, step 8 (physics, Play and Stop)

1. **Jolt Physics** (MIT) behind an adapter of our own in `modules/physics`. No Jolt types in
   public headers.
   *Test:* a ball falls as far as the formula says; a stack of boxes comes to rest.
2. **Components:** a body (fixed or moving, mass, friction, bounce) and a collider (box,
   sphere, plane, convex hull of a model). Scene format 3.
3. **Fixed time step**, independent of the frame rate, with interpolation for drawing.
   *Test:* the same scene gives the same result at 30 and at 144 frames per second.
4. **Play and Stop** in Studio, on a copy of the scene.
   *Test:* after Stop, the scene is byte for byte what it was, and undo still works.
5. **Studio:** edit the components, and show the colliders.

Step 8 is done when acceptance test 3 of the [roadmap](../roadmap.md) passes.

## Left over from step 7

- Acceptance test 2 compares with a reference picture automatically. This needs a picture of
  the surroundings (environment map), since the references have one.
- Shadows for the sun. Planned for 0.5, but scenes look flat without them, so consider a
  simple version earlier.
