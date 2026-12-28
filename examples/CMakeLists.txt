add_executable(nexforge_triangle triangle/main.cpp)
target_link_libraries(nexforge_triangle PRIVATE nexforge::platform nexforge::ray)
nexforge_configure_target(nexforge_triangle)
