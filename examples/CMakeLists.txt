# Window, command line and frame loop shared by the examples.
add_library(nexforge_example_app STATIC common/example_app.cpp)
target_include_directories(nexforge_example_app PUBLIC common)
target_link_libraries(nexforge_example_app PUBLIC nexforge::platform nexforge::ray)
nexforge_configure_target(nexforge_example_app)

add_executable(nexforge_triangle triangle/main.cpp)
target_link_libraries(nexforge_triangle PRIVATE nexforge_example_app)
nexforge_configure_target(nexforge_triangle)

add_executable(nexforge_shapes shapes/main.cpp)
target_link_libraries(nexforge_shapes PRIVATE nexforge_example_app nexforge::scene)
nexforge_configure_target(nexforge_shapes)
