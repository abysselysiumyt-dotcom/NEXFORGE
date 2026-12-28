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

- A real GPU of any brand, and any real Windows PC.
- Visual Studio (MSVC). The presets and CI job are written but have never run.
- GitHub Actions. The workflow was checked with a linter only.
- Wayland, high-DPI screens, several monitors, minimising by hand.

## Limitations

- Each Vulkan resource gets its own memory allocation. This is fine for the few there
  are now. It must change before meshes (see NEXT_TASKS).
- Resizing waits for the GPU to go idle. After that wait a presentation may in theory
  still use a semaphore that is about to be destroyed. Vulkan offers no way to know
  without `VK_KHR_swapchain_maintenance1`. We have not seen it cause a problem.
- While a window is being dragged or resized on Windows, drawing pauses, because
  Windows blocks the event loop.
- On Windows, file names given on the command line only work if they can be written in
  the system's code page.
- The PNG files are uncompressed, about 3.5 MB at 1280x720.
