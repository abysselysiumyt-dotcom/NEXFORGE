# Next tasks

## Only the founder can do these

1. Use Studio on a real PC, and record the GPU (`check_gpu.bat` or
   `nexforge_shapes --list-gpus`) in [BUILD_STATUS.md](BUILD_STATUS.md).
2. Create the GitHub repository, push, and check that CI passes. The Visual Studio
   build has never been run.
3. Deal with the "Founder decisions" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

Two acceptance tests need people. Somebody who has never seen NEXFORGE builds a scene of ten
objects, saves it and opens it again, without help (step 4), and arranges it without typing a
number (step 5). Note where they hesitate.

## Next: Foundation 0.1, step 7 (models, textures, materials and lights)

The largest step so far. Each item is one pull request with its tests.

1. **Choose a glTF loader:** fastgltf (MIT) or cgltf (MIT). Record it as ADR-0022. Files come
   from strangers, so feed it damaged ones under the sanitizers.
2. **Images:** read PNG and JPEG with stb_image, make mipmaps, and choose sRGB or linear by
   use. This replaces our own PNG code where reading is needed.
3. **Materials in Ray:** base colour, metallic, roughness, normal map, occlusion, emission.
   Per-object data no longer fits in push constants (ADR-0012), so this needs buffers and
   descriptor sets.
4. **Lights:** directional and point lights as components; physically based shading; tone
   mapping. Remove the fixed preview light.
   *Test:* a white furnace test; the reference spheres of the glTF sample models.
5. **Import** a GLB into `assets/` and use it in scenes through a stable asset ID. Scene format
   version 2, which still reads version 1.
   *Test:* moving or renaming the source file does not break scenes.
6. **Studio:** drag a model from the files panel into the viewport; edit materials and lights
   in the inspector.
7. **Picking and outlines** for detailed models (see ADR-0018).

Step 7 is done when a Khronos sample model looks like its reference picture, on Windows and
Linux.

Then comes step 8: physics, and Play and Stop.
