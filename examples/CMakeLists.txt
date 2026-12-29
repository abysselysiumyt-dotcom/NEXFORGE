# Window, command line and frame loop shared by the examples.
add_library(nexforge_example_app STATIC common/example_app.cpp)
target_include_directories(nexforge_example_app PUBLIC common)
target_link_libraries(nexforge_example_app PUBLIC nexforge::platform nexforge::ray)
nexforge_configure_target(nexforge_example_app)

add_executable(nexforge_triangle triangle/main.cpp)
target_link_libraries(nexforge_triangle PRIVATE nexforge_example_app)
nexforge_configure_target(nexforge_triangle)

add_executable(nexforge_shapes shapes/main.cpp)
target_link_libraries(nexforge_shapes PRIVATE nexforge_example_app nexforge::project nexforge::scene_renderer)
# The program looks for its scene next to itself.
add_custom_command(TARGET nexforge_shapes POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_CURRENT_SOURCE_DIR}/shapes/shapes.nfscene
          $<TARGET_FILE_DIR:nexforge_shapes>
  VERBATIM)
nexforge_configure_target(nexforge_shapes)
