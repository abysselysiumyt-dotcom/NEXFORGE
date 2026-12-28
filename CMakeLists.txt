cmake_minimum_required(VERSION 3.25)

project(NEXFORGE
  VERSION 0.1.0
  DESCRIPTION "Open-source game engine and 3D creation platform"
  LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "NEXFORGE supports 64-bit targets only.")
endif()

option(NEXFORGE_BUILD_TESTS "Build unit and GPU tests" ON)
option(NEXFORGE_BUILD_EXAMPLES "Build the example programs" ON)
option(NEXFORGE_BUILD_EDITOR "Build NEXFORGE Studio" ON)
option(NEXFORGE_WARNINGS_AS_ERRORS "Treat compiler warnings in NEXFORGE code as errors" OFF)
set(NEXFORGE_SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. 'address,undefined' (GCC/Clang only)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)
include(NexforgeTarget)

add_subdirectory(third_party)

add_subdirectory(engine)
add_subdirectory(modules)
if(NEXFORGE_BUILD_EDITOR)
  add_subdirectory(editor)
endif()

if(NEXFORGE_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(NEXFORGE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
