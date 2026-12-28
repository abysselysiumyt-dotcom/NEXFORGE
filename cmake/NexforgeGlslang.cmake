# Fallback shader compiler build. Only included when glslang is not installed.

include(FetchContent)

set(ENABLE_OPT OFF CACHE INTERNAL "")
set(ENABLE_HLSL OFF CACHE INTERNAL "")
set(ENABLE_PCH OFF CACHE INTERNAL "")
set(GLSLANG_TESTS OFF CACHE INTERNAL "")
set(GLSLANG_ENABLE_INSTALL OFF CACHE INTERNAL "")

FetchContent_Declare(glslang
  URL https://github.com/KhronosGroup/glslang/archive/e1b562a8bed273a02f30b59b66a5d499793cede5.tar.gz
  URL_HASH SHA256=907174a24713c6202c146f164bf81783f1fbc79c8cb821a30f18f159eb980312
  SYSTEM)
FetchContent_MakeAvailable(glslang)
