# NEXFORGE Ray: the renderer.
# Nothing in include/ may mention Vulkan. The backend lives in src/vulkan/.

include(NexforgeShaders)

add_library(nexforge_ray STATIC
  src/vulkan/allocator.cpp
  src/vulkan/atmosphere.cpp
  src/vulkan/culling.cpp
  src/vulkan/device.cpp
  src/vulkan/draw_list.cpp
  src/vulkan/environment.cpp
  src/vulkan/readback.cpp
  src/vulkan/gpu_selection.cpp
  src/vulkan/grid_pass.cpp
  src/vulkan/instance.cpp
  src/vulkan/material_store.cpp
  src/vulkan/mesh_pass.cpp
  src/vulkan/mesh_store.cpp
  src/vulkan/particle_pass.cpp
  src/vulkan/particle_schedule.cpp
  src/vulkan/profiler.cpp
  src/vulkan/renderer.cpp
  src/vulkan/scene_buffers.cpp
  src/vulkan/swapchain.cpp
  src/vulkan/swapchain_policy.cpp
  src/vulkan/texture_store.cpp
  src/vulkan/ui_pass.cpp
  src/vulkan/uploader.cpp
  src/vulkan/vulkan_common.cpp)
add_library(nexforge::ray ALIAS nexforge_ray)

target_include_directories(nexforge_ray PUBLIC include PRIVATE src)
target_link_libraries(nexforge_ray
  PUBLIC nexforge::geometry nexforge::platform_api
  PRIVATE volk GPUOpen::VulkanMemoryAllocator)
nexforge_configure_target(nexforge_ray)
nexforge_embed_shaders(nexforge_ray
  shaders/atmosphere.frag shaders/cloud_noise.comp shaders/clouds.frag shaders/fullscreen.vert
  shaders/shadow.vert shaders/shadow.frag shaders/sky.frag
  shaders/grid.vert shaders/grid.frag shaders/particle.vert shaders/particle.frag shaders/mesh.vert shaders/mesh.frag shaders/ui.vert shaders/ui.frag)
