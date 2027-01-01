# Unit tests need no GPU and no display. GPU and window tests report "Skipped"
# when the machine cannot run them. Set NEXFORGE_TEST_NO_SKIP=1 to turn a skip
# into a failure, as CI does.

add_executable(nexforge_unit_tests
  unit/main.cpp
  unit/test_culling.cpp
  unit/test_file_actions.cpp
  unit/test_geometry.cpp
  unit/test_gpu_selection.cpp
  unit/test_handle_pool.cpp
  unit/test_image.cpp
  unit/test_log.cpp
  unit/test_math.cpp
  unit/test_animation.cpp
  unit/test_asset_library.cpp
  unit/test_material.cpp
  unit/test_model.cpp
  unit/test_modeling.cpp
  unit/test_modules.cpp
  unit/test_orbit_camera.cpp
  unit/test_particles.cpp
  unit/test_physics.cpp
  unit/test_profiler.cpp
  unit/test_project.cpp
  unit/test_ray.cpp
  unit/test_result.cpp
  unit/test_scene.cpp
  unit/test_scene_file.cpp
  unit/test_skin.cpp
  unit/test_sky.cpp
  unit/test_swapchain_policy.cpp
  unit/test_water.cpp)
target_link_libraries(nexforge_unit_tests
  PRIVATE nexforge::material nexforge::model nexforge::project nexforge::scene_physics nexforge::scene_renderer volk doctest::doctest)
target_include_directories(nexforge_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/modules/ray/src)
target_compile_definitions(nexforge_unit_tests PRIVATE
  NEXFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
nexforge_configure_target(nexforge_unit_tests)
add_test(NAME unit COMMAND nexforge_unit_tests)

add_executable(nexforge_gpu_tests gpu/main.cpp gpu/test_batches.cpp gpu/test_material_cache.cpp gpu/test_material_settings.cpp gpu/test_materials.cpp gpu/test_meshes.cpp gpu/test_offscreen.cpp
  gpu/test_particles.cpp gpu/test_profiler.cpp gpu/test_programmed_materials.cpp gpu/test_scene_renderer.cpp gpu/test_skin.cpp gpu/test_sky.cpp
  gpu/test_ui.cpp gpu/test_water.cpp)
target_link_libraries(nexforge_gpu_tests PRIVATE nexforge::scene_physics nexforge::material nexforge::scene_renderer doctest::doctest)
nexforge_configure_target(nexforge_gpu_tests)
add_test(NAME gpu COMMAND nexforge_gpu_tests)

add_executable(nexforge_window_tests window/main.cpp window/test_window.cpp)
target_link_libraries(nexforge_window_tests
  PRIVATE nexforge::platform nexforge::ray doctest::doctest)
nexforge_configure_target(nexforge_window_tests)
add_test(NAME window COMMAND nexforge_window_tests)

if(NEXFORGE_BUILD_EDITOR)
  target_sources(nexforge_unit_tests PRIVATE unit/test_document.cpp unit/test_frame_history.cpp unit/test_gizmo.cpp unit/test_keyframes.cpp unit/test_material_editor.cpp unit/test_mesh_editor.cpp unit/test_recovery.cpp unit/test_rig_editor.cpp)
  target_link_libraries(nexforge_unit_tests PRIVATE nexforge::editor_document)
  target_sources(nexforge_gpu_tests PRIVATE gpu/test_studio.cpp)
  target_link_libraries(nexforge_gpu_tests PRIVATE nexforge::studio)
endif()

set_tests_properties(gpu window PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 2400)
# Window tests move and resize real windows, so nothing else should run then.
set_tests_properties(window PROPERTIES RUN_SERIAL ON)

if(NEXFORGE_SANITIZE)
  # The Vulkan loader unloads drivers when an instance is destroyed. Memory that
  # a driver keeps for its lifetime then looks leaked, so keep drivers loaded.
  # Leaks in NEXFORGE are still found.
  set_property(TEST gpu window APPEND PROPERTY
    ENVIRONMENT VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME architecture
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_architecture.py)
else()
  message(WARNING "Python 3 was not found, so the architecture test is not registered.")
endif()
