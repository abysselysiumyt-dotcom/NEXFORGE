# NEXFORGE Ray: the renderer.
# Nothing in include/ may mention Vulkan. The backend lives in src/vulkan/.

include(NexforgeEmbed)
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
  src/vulkan/particle_data.cpp
  src/vulkan/particle_pass.cpp
  src/vulkan/particle_schedule.cpp
  src/vulkan/particle_simulation.cpp
  src/vulkan/profiler.cpp
  src/vulkan/renderer.cpp
  src/vulkan/scene_buffers.cpp
  src/vulkan/shader_compiler.cpp
  src/vulkan/shader_store.cpp
  src/vulkan/skin_pass.cpp
  src/vulkan/swapchain.cpp
  src/vulkan/swapchain_policy.cpp
  src/vulkan/texture_store.cpp
  src/vulkan/ui_pass.cpp
  src/vulkan/uploader.cpp
  src/vulkan/vulkan_common.cpp
  src/vulkan/water_pass.cpp)
add_library(nexforge::ray ALIAS nexforge_ray)

target_include_directories(nexforge_ray PUBLIC include PRIVATE src)
target_link_libraries(nexforge_ray
  PUBLIC nexforge::geometry nexforge::platform_api
  PRIVATE volk GPUOpen::VulkanMemoryAllocator nexforge_glslang)
nexforge_configure_target(nexforge_ray)
nexforge_embed_shaders(nexforge_ray
  shaders/atmosphere.frag shaders/cloud_noise.comp shaders/clouds.frag shaders/fullscreen.vert
  shaders/material_shadow.vert shaders/shadow.vert shaders/shadow.frag shaders/sky.frag
  shaders/grid.vert shaders/grid.frag shaders/particle.vert shaders/particle.frag shaders/particles.comp shaders/skin.comp shaders/underwater.vert shaders/underwater.frag shaders/water.vert shaders/water.frag shaders/mesh.vert shaders/mesh.frag shaders/ui.vert shaders/ui.frag)
# Materials made of nodes are compiled while the program runs, and need these then.
foreach(shader cloud_shape environment lighting material material_inputs material_vertex mesh_inputs
        scene surface)
  nexforge_embed_file(nexforge_ray ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}.glsl ${shader}_glsl)
endforeach()
