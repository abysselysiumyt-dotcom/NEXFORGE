# Imported 3D models: meshes, materials and pictures in main memory. No GPU code.

add_library(nexforge_model STATIC src/gltf.cpp)
add_library(nexforge::model ALIAS nexforge_model)
target_include_directories(nexforge_model PUBLIC include)
target_link_libraries(nexforge_model
  PUBLIC nexforge::core nexforge::geometry
  PRIVATE nexforge_cgltf)
nexforge_configure_target(nexforge_model)
