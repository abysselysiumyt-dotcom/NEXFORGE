# Compiles GLSL to SPIR-V at build time and embeds it as a C++ header.
#
# The compiler is glslang. An installed copy is used when there is one (it is
# part of the Vulkan SDK, and of the "glslang-tools" package on Debian/Ubuntu).
# Otherwise the pinned version that NEXFORGE contains is used, so the Vulkan SDK is
# not required. SPIR-V is never committed to the repository.

include_guard(GLOBAL)

find_program(NEXFORGE_GLSLANG_EXECUTABLE
  NAMES glslang glslangValidator
  HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin"
  DOC "glslang shader compiler")

if(NEXFORGE_GLSLANG_EXECUTABLE)
  message(STATUS "Shader compiler: ${NEXFORGE_GLSLANG_EXECUTABLE}")
  set(NEXFORGE_GLSLANG_COMMAND "${NEXFORGE_GLSLANG_EXECUTABLE}" CACHE INTERNAL "")
elseif(CMAKE_CROSSCOMPILING)
  message(FATAL_ERROR "Cross-compiling needs glslang installed on the build machine.")
else()
  message(STATUS "Shader compiler: not installed, building glslang from source")
  set(NEXFORGE_GLSLANG_COMMAND "$<TARGET_FILE:glslang-standalone>" CACHE INTERNAL "")
endif()

include(NexforgeGlslang)

# nexforge_embed_shaders(<target> <shader>...)
#
# shaders/triangle.vert becomes "shaders/triangle_vert.hpp", which defines
# `const uint32_t triangle_vert[]`.
function(nexforge_embed_shaders target)
  set(output_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
  file(MAKE_DIRECTORY ${output_dir}/shaders)
  set(headers)
  foreach(shader IN LISTS ARGN)
    get_filename_component(source ${shader} ABSOLUTE)
    get_filename_component(file_name ${shader} NAME)
    string(REPLACE "." "_" symbol ${file_name})
    set(header ${output_dir}/shaders/${symbol}.hpp)
    # Any shader may include the shared files next to it.
    get_filename_component(folder ${source} DIRECTORY)
    file(GLOB shared CONFIGURE_DEPENDS ${folder}/*.glsl)
    set(depends ${source} ${shared})
    if(TARGET glslang-standalone)
      list(APPEND depends glslang-standalone)
    endif()
    add_custom_command(
      OUTPUT ${header}
      COMMAND ${NEXFORGE_GLSLANG_COMMAND} --quiet --target-env vulkan1.3
              --vn ${symbol} -o ${header} ${source}
      DEPENDS ${depends}
      COMMENT "Compiling shader ${file_name}"
      VERBATIM)
    list(APPEND headers ${header})
  endforeach()
  target_sources(${target} PRIVATE ${headers})
  target_include_directories(${target} PRIVATE ${output_dir})
endfunction()
