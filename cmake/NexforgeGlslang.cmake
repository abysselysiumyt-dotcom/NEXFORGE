# glslang turns GLSL into SPIR-V. NEXFORGE Ray contains it, for materials that are made of nodes.
# Its command line program is only built when none is installed.

include_guard(GLOBAL)
include(FetchContent)

set(ENABLE_OPT OFF CACHE INTERNAL "")
set(ENABLE_HLSL OFF CACHE INTERNAL "")
set(ENABLE_PCH OFF CACHE INTERNAL "")
set(GLSLANG_TESTS OFF CACHE INTERNAL "")
set(GLSLANG_ENABLE_INSTALL OFF CACHE INTERNAL "")
if(NEXFORGE_SANITIZE)
  set(ENABLE_RTTI ON CACHE INTERNAL "") # The sanitizers look at the types of objects.
endif()
if(NEXFORGE_GLSLANG_EXECUTABLE)
  set(ENABLE_GLSLANG_BINARIES OFF CACHE INTERNAL "")
else()
  set(ENABLE_GLSLANG_BINARIES ON CACHE INTERNAL "")
endif()

FetchContent_Declare(glslang
  URL https://github.com/KhronosGroup/glslang/archive/e1b562a8bed273a02f30b59b66a5d499793cede5.tar.gz
  URL_HASH SHA256=907174a24713c6202c146f164bf81783f1fbc79c8cb821a30f18f159eb980312
  SYSTEM)
FetchContent_MakeAvailable(glslang)

add_library(nexforge_glslang INTERFACE)
target_link_libraries(nexforge_glslang INTERFACE glslang glslang-default-resource-limits)
target_include_directories(nexforge_glslang SYSTEM INTERFACE ${glslang_SOURCE_DIR})
