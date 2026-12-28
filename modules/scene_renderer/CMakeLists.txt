# Connects scenes to NEXFORGE Ray, so that neither has to know about the other.

add_library(nexforge_scene_renderer STATIC src/scene_picker.cpp src/scene_renderer.cpp)
add_library(nexforge::scene_renderer ALIAS nexforge_scene_renderer)
target_include_directories(nexforge_scene_renderer PUBLIC include)
target_link_libraries(nexforge_scene_renderer PUBLIC nexforge::ray nexforge::scene)
nexforge_configure_target(nexforge_scene_renderer)
