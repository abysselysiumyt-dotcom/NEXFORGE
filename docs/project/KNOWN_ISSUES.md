# Known issues

## Founder decisions

These block a public launch, not development.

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
- Visual Studio (MSVC). The presets and CI job are written but have never run.
- GitHub Actions. The workflow was checked with a linter only.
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
- Entities without a shape can only be selected in the hierarchy.
- Uploading a mesh waits for the GPU. This is fine while loading, but not during play.
- The light is a fixed preview light. There are no shadows and no anti-aliasing.
- World positions are recalculated for the whole scene in every frame. Measure this before
  scenes become large.
- Moving an entity to a parent that is both rotated and unevenly scaled can change its
  shape slightly, since a transform cannot express shear.
- Scene files with a repeated field are accepted, and the last one counts.
- Objects are neither culled nor batched. Each one is its own draw call.
- Resizing waits for the GPU to go idle. After that wait a presentation may in theory
  still use a semaphore that is about to be destroyed. Vulkan offers no way to know
  without `VK_KHR_swapchain_maintenance1`. We have not seen it cause a problem.
- While a window is being dragged or resized on Windows, drawing pauses, because
  Windows blocks the event loop.
- On Windows, the examples (not Studio) only accept file names on the command line that can
  be written in the system's code page.
- The PNG files are uncompressed, about 3.5 MB at 1280x720.
