# Entities, their hierarchy, scene files and cameras. No GPU code.

add_library(nexforge_scene STATIC
  src/animation.cpp
  src/effects.cpp
  src/formula.cpp
  src/orbit_camera.cpp
  src/particles.cpp
  src/scene.cpp
  src/scene_file.cpp
  src/shape_mesh.cpp
  src/skin.cpp
  src/sky.cpp
  src/transform.cpp
  src/water.cpp)
add_library(nexforge::scene ALIAS nexforge_scene)
target_include_directories(nexforge_scene PUBLIC include)
target_link_libraries(nexforge_scene
  PUBLIC nexforge::core nexforge::geometry
  PRIVATE nlohmann_json::nlohmann_json)
nexforge_configure_target(nexforge_scene)
