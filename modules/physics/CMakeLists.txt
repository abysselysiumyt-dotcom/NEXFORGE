# Bodies that fall and collide. Knows nothing about scenes. Jolt Physics does the work, but
# nothing outside of src/ may know that.

add_library(nexforge_physics STATIC src/jolt_world.cpp)
add_library(nexforge::physics ALIAS nexforge_physics)
target_include_directories(nexforge_physics PUBLIC include)
target_link_libraries(nexforge_physics PUBLIC nexforge::core PRIVATE Jolt)
nexforge_configure_target(nexforge_physics)
