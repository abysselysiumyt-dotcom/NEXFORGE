# Project folders and the paths inside them.

add_library(nexforge_project STATIC src/asset_library.cpp src/file_actions.cpp src/project.cpp)
add_library(nexforge::project ALIAS nexforge_project)
target_include_directories(nexforge_project PUBLIC include)
target_link_libraries(nexforge_project
  PUBLIC nexforge::core
  PRIVATE nlohmann_json::nlohmann_json)
nexforge_configure_target(nexforge_project)
