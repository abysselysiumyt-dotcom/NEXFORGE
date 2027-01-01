# Mesh data and shape generators. No GPU code.

add_library(nexforge_geometry STATIC
  src/mesh_data.cpp
  src/mesh_tools.cpp
  src/poly_mesh.cpp
  src/primitives.cpp
  src/ray.cpp
  src/skin.cpp)
add_library(nexforge::geometry ALIAS nexforge_geometry)
target_include_directories(nexforge_geometry PUBLIC include)
target_link_libraries(nexforge_geometry PUBLIC nexforge::core)
nexforge_configure_target(nexforge_geometry)
