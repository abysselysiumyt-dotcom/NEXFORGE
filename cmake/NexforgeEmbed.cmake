# nexforge_embed_file(<target> <file> <symbol>)
#
# Puts a file into the program. "embedded/<symbol>.hpp" then defines
# `inline constexpr unsigned char <symbol>[]`.
function(nexforge_embed_file target file symbol)
  set(output_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
  set(header ${output_dir}/embedded/${symbol}.hpp)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(READ ${file} bytes HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
  file(CONFIGURE OUTPUT ${header}
    CONTENT "#pragma once\ninline constexpr unsigned char ${symbol}[] = {${bytes}};\n")
  target_include_directories(${target} PRIVATE ${output_dir})
endfunction()
