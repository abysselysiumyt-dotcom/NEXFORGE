# NEXFORGE Ray: the renderer.
# Nothing in include/ may mention Vulkan. The backend lives in src/vulkan/.

include(NexforgeShaders)

add_library(nexforge_ray STATIC
  src/vulkan/device.cpp
  src/vulkan/frame_target.cpp
  src/vulkan/gpu_selection.cpp
  src/vulkan/instance.cpp
  src/vulkan/renderer.cpp
  src/vulkan/swapchain.cpp
  src/vulkan/swapchain_policy.cpp
  src/vulkan/triangle_pass.cpp
  src/vulkan/vulkan_common.cpp)
add_library(nexforge::ray ALIAS nexforge_ray)

target_include_directories(nexforge_ray PUBLIC include PRIVATE src)
target_link_libraries(nexforge_ray
  PUBLIC nexforge::platform_api
  PRIVATE volk)
nexforge_configure_target(nexforge_ray)
nexforge_embed_shaders(nexforge_ray shaders/triangle.vert shaders/triangle.frag)
