# NEXFORGE Studio. Nothing outside this folder may use it.

# The scene being edited, with undo, and the tools to change it. No interface, so it can be tested on its own.
add_library(nexforge_editor_document STATIC
  src/commands.cpp src/document.cpp src/frame_history.cpp src/gizmo.cpp src/keyframes.cpp src/material_editor.cpp src/mesh_editor.cpp src/recovery.cpp src/rig_editor.cpp src/settings.cpp)
add_library(nexforge::editor_document ALIAS nexforge_editor_document)
target_include_directories(nexforge_editor_document PUBLIC include)
target_link_libraries(nexforge_editor_document
  PUBLIC nexforge::geometry nexforge::material nexforge::scene
  PRIVATE nlohmann_json::nlohmann_json)
nexforge_configure_target(nexforge_editor_document)

# The interface.
include(NexforgeEmbed)
add_library(nexforge_studio_ui STATIC
  src/file_browser.cpp
  src/imgui_layer.cpp
  src/panels/console_panel.cpp
  src/effect_previews.cpp
  src/effect_source.cpp
  src/panels/effects_panel.cpp
  src/panels/files_panel.cpp
  src/panels/hierarchy_panel.cpp
  src/panels/inspector_panel.cpp
  src/panels/material_graph.cpp
  src/panels/materials_panel.cpp
  src/panels/module_stack.cpp
  src/panels/performance_panel.cpp
  src/panels/rig_panel.cpp
  src/panels/viewport_modeling.cpp
  src/panels/viewport_panel.cpp
  src/panels/viewport_rigging.cpp
  src/panels/timeline_panel.cpp
  src/start_screen.cpp
  src/studio.cpp
  src/ui/logo.cpp
  src/ui/theme.cpp
  src/ui/widgets.cpp)
add_library(nexforge::studio ALIAS nexforge_studio_ui)
target_include_directories(nexforge_studio_ui PUBLIC include PRIVATE src)
target_link_libraries(nexforge_studio_ui
  PUBLIC nexforge::editor_document nexforge::platform nexforge::project
         nexforge::scene_physics nexforge::scene_renderer
  PRIVATE nexforge_imgui)
nexforge_configure_target(nexforge_studio_ui)
nexforge_embed_file(nexforge_studio_ui ${NEXFORGE_FONT_REGULAR} inter_regular)
nexforge_embed_file(nexforge_studio_ui ${NEXFORGE_FONT_BOLD} inter_semibold)
nexforge_embed_file(nexforge_studio_ui ${NEXFORGE_FONT_ICONS} lucide)

add_executable(nexforge_studio src/main.cpp)
target_link_libraries(nexforge_studio PRIVATE nexforge::studio)
nexforge_configure_target(nexforge_studio)
if(WIN32)
  # No console window. Problems are shown in a message box and in the log file.
  set_target_properties(nexforge_studio PROPERTIES WIN32_EXECUTABLE ON)
  enable_language(RC)
  target_sources(nexforge_studio PRIVATE resources/studio.rc)
  if(MSVC)
    target_link_options(nexforge_studio PRIVATE /ENTRY:mainCRTStartup)
  endif()
endif()
