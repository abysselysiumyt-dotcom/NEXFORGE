# platform_api: interfaces only. A renderer can depend on it without pulling in
# a window library, so headless tools and servers stay small.
add_library(nexforge_platform_api INTERFACE)
add_library(nexforge::platform_api ALIAS nexforge_platform_api)
target_include_directories(nexforge_platform_api INTERFACE include)
target_link_libraries(nexforge_platform_api INTERFACE nexforge::core)

# platform: the GLFW implementation.
add_library(nexforge_platform STATIC src/executable.cpp src/glfw_platform.cpp)
add_library(nexforge::platform ALIAS nexforge_platform)
target_link_libraries(nexforge_platform
  PUBLIC nexforge::platform_api
  PRIVATE glfw Vulkan::Headers)
nexforge_configure_target(nexforge_platform)
