# Third-party dependencies

CMake downloads these at configure time. Each is pinned to one commit and checked
against a SHA-256 hash in `third_party/CMakeLists.txt` or
`cmake/NexforgeGlslang.cmake`. Nothing is copied into this repository except the
licence texts in `licenses/`.

| Name | Version | Commit | Licence | Used by | In shipped programs |
| --- | --- | --- | --- | --- | --- |
| [GLFW](https://github.com/glfw/glfw) | 3.4 | `7b6aead9` | Zlib | `engine/platform` | Yes |
| [volk](https://github.com/zeux/volk) | SDK 1.4.363.0 | `54fc0d7a` | MIT | `modules/ray` | Yes |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | SDK 1.4.363.0 | `6802bb47` | Apache-2.0 OR MIT | `modules/ray`, `engine/platform` | Yes |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | 3.5.0 | `0f1a757d` | MIT | `modules/ray` | Yes |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | release archive | MIT | `engine/scene`, `engine/project`, `editor` | Yes |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15 | release archive | MIT | `engine/model` | Yes |
| [stb_image](https://github.com/nothings/stb) | 2.34 | `21866938` | MIT or public domain | `engine/core` | Yes |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics) | 5.7.0 | `cf16769b` | MIT | `modules/physics` | Yes |
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.93.1, docking branch | `144727fa` | MIT | `editor` | In Studio |
| [Inter](https://github.com/rsms/inter) font, Regular and SemiBold | npm `@expo-google-fonts/inter` 0.4.3 | release archive | OFL-1.1 | `editor` | In Studio |
| [Lucide](https://github.com/lucide-icons/lucide) symbols | npm `lucide-static` 1.96.0 | release archive | ISC, some MIT | `editor` | In Studio |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | `2d0a9359` | MIT | `tests` | No |
| [glslang](https://github.com/KhronosGroup/glslang) | SDK 1.4.363.0 | `e1b562a8` | Several, see `licenses/glslang.txt` | `modules/ray` for materials made of nodes, and at build time if it is not installed | Yes |

GitHub Actions uses `actions/checkout` (MIT).

Planned but not used yet: SQLite.

## Changing a dependency

1. Read its changelog and licence.
2. Update the commit and hash in CMake: `sha256sum` of the downloaded archive.
3. Update this table and the file in `licenses/`.
4. Run all the tests on Windows and Linux.
