# Core depends on the C++ standard library, and on stb_image for reading pictures.

find_package(Threads REQUIRED)

add_library(nexforge_core STATIC
  src/assert.cpp
  src/error.cpp
  src/file.cpp
  src/image.cpp
  src/log.cpp
  src/image_reader.cpp
  src/math.cpp
  src/unique_id.cpp)
add_library(nexforge::core ALIAS nexforge_core)

target_include_directories(nexforge_core PUBLIC include)
target_link_libraries(nexforge_core PUBLIC Threads::Threads PRIVATE nexforge_stb)
target_compile_definitions(nexforge_core PUBLIC NEXFORGE_VERSION="${PROJECT_VERSION}")
nexforge_configure_target(nexforge_core)
