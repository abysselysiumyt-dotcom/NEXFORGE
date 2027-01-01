# Known issues

## Founder decisions

These block a public launch, not development.

- **Origin of the logo.** The anvil in `editor/src/ui/logo.cpp`, `editor/resources/nexforge.ico` and
  `docs/images/logo.png` was traced from a picture that the founder sent. Confirm that he made it or
  may use it in an open-source project and as a mark. If not, replace these files.
- **Contact for the Code of Conduct.** Reports need an address. The file says that
  none exists yet. Add one before inviting contributors.
- **Private vulnerability reporting** has to be switched on in the GitHub settings,
  or the instructions in `SECURITY.md` do not work.
- **The name.** No trademark or company-name search has been done for "NEXFORGE". Do
  one, in India and elsewhere, before spending effort on branding.
- **Licence review.** Apache 2.0 is in place but has not been reviewed by a lawyer.

## Not tested

- Studio on a real GPU. The founder reported on 2026-12-28 that the step 3 test build works
  on a Windows PC; which GPU it has is not recorded.
- Programs built with Visual Studio have not been used by hand. CI builds them and runs the unit
  tests, but its Windows computers cannot draw.
- Wayland, high-DPI screens, several monitors, minimising by hand, touchpads.

- What the tests can miss: Ubuntu 24.04's validation layer (1.3.275) does not notice when
  the depth image is never put into the right layout. A newer one from the Vulkan SDK may.
  Wrong ordering between frames is detected.

## Limitations

- The interface font has Latin, Greek and Cyrillic letters only. Names in Hindi and other
  Indian languages are saved and opened correctly but shown as placeholder signs. Dear ImGui
  also does not join letters as these scripts need, so this takes more than another font.
- Keyboard shortcuts follow key positions of a US keyboard.
- The hierarchy panel draws every open entry and will be slow with many thousands.
- Outlines and handles are drawn over everything, also when something is in front. The part
  of an outline that reaches behind the camera is left out.
- After a crash, up to a minute of work is missing. The history for undo is not recovered.
- The files panel cannot rename or delete yet. Use the system's file manager.
- With several objects selected, the inspector shows and changes only the last one.
- Objects in clear water can be selected through its surface, deeper ones only in the hierarchy.
- Entities that show nothing and are no lights can only be selected in the hierarchy.
- Uploading a mesh or texture waits for the GPU. This is fine while loading, but not during play.
- Only position, rotation and scale can be animated, not colours or lights. Animations in glTF
  files are not imported. There are no curves to edit, only three kinds of easing.
- Rotations go the short way round. For a full turn, set a key at every quarter, or use the
  ready-made "Spin around".
- Modeling: bevels have one step, not a round profile. There is no knife, mirror, bridge,
  proportional editing or combining of shapes (boolean), and no texture coordinates to edit.
- Imported models cannot be modeled, and modeled shapes cannot be exported to other programs.
- Modeling was tested with small shapes. With many thousands of faces, tools that follow the mouse
  will be slow, since they begin again in every frame.
- Moving objects are solid without their dents, also modeled ones. Fixed ones have their exact form.
- Keys cannot be copied and pasted yet.
- Colliders do not follow an animated scale.
- Moving models are solid as one hull for each part, without dents. A moving cup is closed.
- Colliders cannot be shown or changed. There are no joints, triggers or player controls.
- Things that fall off the world fall forever while the scene is played.
- The inspector shows the values from before Play while a scene is played.
- Very different masses on top of each other (more than about 1 to 10) make stacks springy.
- Physics uses one thread. See BUILD_STATUS.md for its speed.
- Cut-outs, such as leaves, have hard edges, except with the best quality.
- Only the strongest sun or moon throws shadows, lamps never do. There are none in pictures
  with a parallel projection.
- Fog is not brighter where the sun reaches it.
- Clouds are painted coarser while the view or the time moves, and get sharp when it rests.
- Sky and clouds are the most expensive part of a picture, and their speed on a real GPU has
  not been measured. A button above the viewport hides them.
- The first picture with a sky takes longer, since its shaders are prepared then.
- Clouds, fog and light do not follow an animation other than through the rotation of Sky.
- Reflections show the sky, but no other objects. Only water mirrors those, and only what is in the
  picture and not hidden. At the edges of what it mirrors, single pixels can be wrong.
- Water: no rivers, no drops that fly up, no waves that break on a shore, and no boats to drive. It is
  not poured and does not run out: a pool whose wall is removed keeps its water.
- Ripples pass through fixed things in the water, and large water has them only 20 m around its middle.
- Water lies also inside of hollow things that float in it, such as a boat.
- See-through things under water are not drawn, and those in front of it are not mirrored by it.
- Every light is calculated for every object, so many lights are slow.
- Transparent materials are drawn solid or cut out. Animations, skeletons that models bring along, morph targets,
  texture transforms, second texture coordinates and compressed glTF files are not
  supported. Studio says so when a model has them.
- glTF files that keep their data in other files cannot be imported. GLB files can.
- Loading a model stops Studio until it is done, for large ones for some seconds.
- Models are outlined with a box. Their own materials cannot be edited, only replaced as a whole.
- Studio looks through the project's folder every two seconds. Measure this with a very large
  project.
- World positions are recalculated for the whole scene in every frame. Measure this before
  scenes become large.
- Moving an entity to a parent that is both rotated and unevenly scaled can change its
  shape slightly, since a transform cannot express shear.
- Scene files with a repeated field are accepted, and the last one counts.
- The Windows program in Wine sometimes does not close when told to with Alt+F4: seen twice on
  2026-12-31, in about 50 tries, and once on 2027-01-01, in 10. It was waited for up to 12 seconds. Never seen on Linux. The scene had
  been saved before. The cause is not known. A script waited with a debugger for it, but
  it did not happen again. Ask whoever sees it on a real PC for the log file.
- Rigging: bones are turned one by one. There is no inverse kinematics (pulling a hand and the arm
  follows), no limits for joints, and poses cannot be kept or mirrored.
- Skeletons and weights of imported files are not read. A model comes in at rest and can get new bones.
- A skeleton cannot be changed while its bones have keys.
- Patterns in materials that depend on "Object position" swim over a bent object. Those that use
  pictures do not.
- While a scene is played, a bent object is as solid as at rest: its collider does not bend.
- Joints that are bent far get thinner, as with every engine that mixes matrices.
- Bind stops Studio until it is done: 0.8 s for 45,000 points and 20 bones, and 6 s for 180,000 (two
  cores).
- Painting on both sides needs a model that is the same on both, with its middle at X = 0.
- Particles pass through objects. They can only land at a height of 0. When their emitter moves,
  they move along instead of leaving a trail. They throw no shadows.
- Materials made of nodes: all objects with a material have the same settings; only "Object colour"
  can differ.
- Glass shows only solid things behind it, and not other glass or particles. Its refraction is an
  estimate: nothing from outside of the picture can appear in it. See-through things are sorted by
  their centre, and large ones that go through each other can be in the wrong order.
- See-through materials throw no shadow.
- World position offset does not change what is hit by a click, the outline or physics. The normals
  stay as they were, so light on large waves is not right.
- Subsurface and Skin guess how thick an object is. Light from the other side of a thin part, such
  as an ear, only comes through as an estimate.
- Not there from Unreal: tessellation, hair, eyes, water as a shading model, subsurface profiles,
  AlphaHoldout, materials for decals, light or the whole picture, material instances and physical
  materials.
- "Normal from height" compares neighbouring pixels. Its edges look jagged from far away or with the
  quality Fast. A normal map is smoother.
- A normal map that was turned with the node Rotate is lit from the wrong side.
- The first time that a material is used, it is compiled, which can stop the picture for a moment.
- A material can have 11 pictures at most.
- After somebody deletes a material, its file is gone. There is no undo for that.
- Size and opacity of particles change evenly over their life, and there are three colours. There are
  no curves, no trails, no shapes of particles other than flat pictures, and they begin in a box.
- An effect in a scene is a copy. Changing its template later does not change it.
- Large particles show a hard line where they go into an object.
- Objects hidden behind others are drawn as well. Different shapes and modeled ones each need
  their own draw call.
- The Performance panel divides the time of a GPU that works in tiles, such as those of phones and
  the software one, only roughly between Objects, Background and Interface.
- Resizing waits for the GPU to go idle. After that wait a presentation may in theory
  still use a semaphore that is about to be destroyed. Vulkan offers no way to know
  without `VK_KHR_swapchain_maintenance1`. We have not seen it cause a problem.
- While a window is being dragged or resized on Windows, drawing pauses, because
  Windows blocks the event loop.
- On Windows, the examples (not Studio) only accept file names on the command line that can
  be written in the system's code page.
- The PNG files are uncompressed, about 3.5 MB at 1280x720.
