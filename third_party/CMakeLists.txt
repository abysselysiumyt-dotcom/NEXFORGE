# Every dependency is pinned to one commit and checked against a SHA-256 hash.
# When you change one, update third_party/DEPENDENCIES.md in the same commit.
#
# To build offline, point CMake at a local copy, for example:
#   -DFETCHCONTENT_SOURCE_DIR_GLFW=/path/to/glfw

include(FetchContent)

# --- Vulkan headers ----------------------------------------------------------
set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE INTERNAL "")
set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE INTERNAL "")
FetchContent_Declare(vulkan_headers
  URL https://github.com/KhronosGroup/Vulkan-Headers/archive/6802bb4733b63ed5efd3adb308a6c885ef180ea1.tar.gz
  URL_HASH SHA256=9044fbb356160e43201dc2094acb44c8a906722a63a35f48fc0f051579db9bb6
  SYSTEM)

# --- volk: loads the Vulkan library at run time ------------------------------
# Header discovery is off so that an installed SDK cannot replace the pinned headers.
set(VOLK_PULL_IN_VULKAN OFF CACHE INTERNAL "")
FetchContent_Declare(volk
  URL https://github.com/zeux/volk/archive/54fc0d7a72887cbfc5b030d26897b2b40ac53fb8.tar.gz
  URL_HASH SHA256=4944450dc3943871a28ce993eaf995309eb29e7000e091309968dba4cd321648
  SYSTEM)

# --- GLFW: windows and input -------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "")
set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "")
set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "")
set(GLFW_INSTALL OFF CACHE INTERNAL "")
FetchContent_Declare(glfw
  URL https://github.com/glfw/glfw/archive/7b6aead9fb88b3623e3b3725ebb42670cbe4c579.tar.gz
  URL_HASH SHA256=169d49096e339caabbc12e1762273c5cb9130a535a282ba46cf5c14ab6e55694
  SYSTEM)

FetchContent_MakeAvailable(vulkan_headers volk glfw)
target_link_libraries(volk PUBLIC Vulkan::Headers)

# --- Vulkan Memory Allocator --------------------------------------------------
set(VMA_ENABLE_INSTALL OFF CACHE INTERNAL "")
FetchContent_Declare(vma
  URL https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/0f1a757da579831283413295cc7f3b47eb521c77.tar.gz
  URL_HASH SHA256=5e72cb8b7f788cb5c9ae8195936fcbb3f4e9a0b14cdf9abb05e472891e9098cf
  SYSTEM)
FetchContent_MakeAvailable(vma)

# --- nlohmann/json: reads scene files ----------------------------------------
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SYSTEM)
FetchContent_MakeAvailable(nlohmann_json)

# --- cgltf: reads glTF models --------------------------------------------------
# Both of these are single headers without CMake files.
FetchContent_Declare(cgltf
  URL https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.tar.gz
  URL_HASH SHA256=84e352092e5cd6aab7f66de62ddb66beb5e6f18d412ca9d12950d7a55bfef25a)
# --- stb_image: reads PNG and JPEG pictures ------------------------------------
FetchContent_Declare(stb
  URL https://github.com/nothings/stb/archive/21866938dc8288aec83f31bb02e655a0d3847cd7.tar.gz
  URL_HASH SHA256=53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c)
FetchContent_MakeAvailable(cgltf stb)
add_library(nexforge_cgltf INTERFACE)
target_include_directories(nexforge_cgltf SYSTEM INTERFACE ${cgltf_SOURCE_DIR})
add_library(nexforge_stb INTERFACE)
target_include_directories(nexforge_stb SYSTEM INTERFACE ${stb_SOURCE_DIR})

# --- Jolt Physics --------------------------------------------------------------
# No instructions that some computers with a Vulkan 1.3 GPU lack. The same results on
# Windows and Linux matter more than the last bit of speed.
foreach(option USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD
    INTERPROCEDURAL_OPTIMIZATION FLOATING_POINT_EXCEPTIONS_ENABLED OVERRIDE_CXX_FLAGS
    ENABLE_ALL_WARNINGS ENABLE_OBJECT_STREAM ENABLE_INSTALL GENERATE_DEBUG_SYMBOLS
    DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE
    USE_STATIC_MSVC_RUNTIME_LIBRARY JPH_USE_DX12 JPH_USE_VK JPH_USE_MTL JPH_USE_CPU_COMPUTE)
  set(${option} OFF CACHE INTERNAL "")
endforeach()
foreach(option CROSS_PLATFORM_DETERMINISTIC CPP_RTTI_ENABLED CPP_EXCEPTIONS_ENABLED)
  set(${option} ON CACHE INTERNAL "")
endforeach()
FetchContent_Declare(jolt
  URL https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v5.7.0.tar.gz
  URL_HASH SHA256=9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc
  SOURCE_SUBDIR Build
  SYSTEM)
FetchContent_MakeAvailable(jolt)

# --- Dear ImGui: the editor's interface --------------------------------------
if(NEXFORGE_BUILD_EDITOR)
  # It has no CMake files of its own.
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.tar.gz
    URL_HASH SHA256=030bb83d923df2e51ab9ec0b899675ec677b7644caf93851f13994a0723b3ce5)
  FetchContent_MakeAvailable(imgui)
  add_library(nexforge_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
  target_include_directories(nexforge_imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp)
  target_compile_definitions(nexforge_imgui PUBLIC
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)
  target_compile_features(nexforge_imgui PUBLIC cxx_std_20)

  # --- Inter and Lucide: letters and symbols of the editor -----------------------
  FetchContent_Declare(inter
    URL https://registry.npmjs.org/@expo-google-fonts/inter/-/inter-0.4.3.tgz
    URL_HASH SHA256=ce7557da2ece87820d79ca4dc58d6f34765d00292361c303e8311acd3eba8884)
  FetchContent_Declare(lucide
    URL https://registry.npmjs.org/lucide-static/-/lucide-static-1.96.0.tgz
    URL_HASH SHA256=55faf332b704730797ac13af8158324f35ac6e700076f9850c537d342a21ee58)
  FetchContent_MakeAvailable(inter lucide)
  set(NEXFORGE_FONT_REGULAR ${inter_SOURCE_DIR}/400Regular/Inter_400Regular.ttf CACHE INTERNAL "")
  set(NEXFORGE_FONT_BOLD ${inter_SOURCE_DIR}/600SemiBold/Inter_600SemiBold.ttf CACHE INTERNAL "")
  set(NEXFORGE_FONT_ICONS ${lucide_SOURCE_DIR}/font/lucide.ttf CACHE INTERNAL "")
endif()

# --- doctest: test framework (not linked into the engine) --------------------
if(NEXFORGE_BUILD_TESTS)
  set(DOCTEST_WITH_TESTS OFF CACHE INTERNAL "")
  set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE INTERNAL "")
  set(DOCTEST_NO_INSTALL ON CACHE INTERNAL "")
  FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/2d0a9359a60c51affe2a9bebb1be1dca47868151.tar.gz
    URL_HASH SHA256=e64542c4ea68e9f381ccf6eae924cfdd652567c87c142d76fe92644fb4608149
    SYSTEM)
  FetchContent_MakeAvailable(doctest)
endif()
