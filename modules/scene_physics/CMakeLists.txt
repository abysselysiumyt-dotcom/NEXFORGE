# Plays scenes: connects them to physics, so that neither has to know about the other.

add_library(nexforge_scene_physics STATIC src/ripple_field.cpp src/scene_player.cpp)
add_library(nexforge::scene_physics ALIAS nexforge_scene_physics)
target_include_directories(nexforge_scene_physics PUBLIC include)
target_link_libraries(nexforge_scene_physics
  PUBLIC nexforge::model nexforge::physics nexforge::scene
  PRIVATE nexforge::geometry)
nexforge_configure_target(nexforge_scene_physics)
