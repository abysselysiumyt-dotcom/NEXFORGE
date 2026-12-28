# Cameras. Entities and the scene hierarchy will be added here.

add_library(nexforge_scene STATIC src/orbit_camera.cpp)
add_library(nexforge::scene ALIAS nexforge_scene)
target_include_directories(nexforge_scene PUBLIC include)
target_link_libraries(nexforge_scene PUBLIC nexforge::core)
nexforge_configure_target(nexforge_scene)
