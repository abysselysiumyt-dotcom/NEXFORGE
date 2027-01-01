# Materials made of nodes: the graph, its file, and the shader code it stands for. No GPU code.

add_library(nexforge_material STATIC
  src/graph.cpp src/material_file.cpp src/node_types.cpp src/program.cpp src/settings.cpp src/templates.cpp)
add_library(nexforge::material ALIAS nexforge_material)
target_include_directories(nexforge_material PUBLIC include)
target_link_libraries(nexforge_material
  PUBLIC nexforge::core
  PRIVATE nlohmann_json::nlohmann_json)
nexforge_configure_target(nexforge_material)
