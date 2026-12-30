# Settings shared by every NEXFORGE-owned target.
# Third-party targets deliberately do not get these.

function(nexforge_configure_target target)
  target_compile_features(${target} PUBLIC cxx_std_20)

  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    if(NEXFORGE_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE
      -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
      -Wnon-virtual-dtor -Woverloaded-virtual)
    if(NEXFORGE_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()

  if(WIN32)
    target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endif()

  if(MSVC)
    # Otherwise standard functions such as std::getenv are reported as unsafe.
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()

  if(NEXFORGE_SANITIZE)
    if(MSVC)
      message(FATAL_ERROR "NEXFORGE_SANITIZE is only supported with GCC and Clang.")
    endif()
    target_compile_options(${target} PRIVATE
      -fsanitize=${NEXFORGE_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    target_link_options(${target} PUBLIC -fsanitize=${NEXFORGE_SANITIZE})
    # The standard library stops at a value that is not there, as that of Visual Studio does.
    target_compile_definitions(${target} PUBLIC _GLIBCXX_ASSERTIONS)
  endif()

  if(MINGW)
    # Ship executables that do not need MinGW runtime DLLs next to them.
    target_link_options(${target} PUBLIC -static)
  endif()
endfunction()
