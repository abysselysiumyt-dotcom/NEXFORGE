# NEXFORGE Studio. Nothing outside this folder may use it.

# The scene being edited, with undo. No interface, so it can be tested on its own.
add_library(nexforge_editor_document STATIC src/commands.cpp src/document.cpp)
add_library(nexforge::editor_document ALIAS nexforge_editor_document)
target_include_directories(nexforge_editor_document PUBLIC include)
target_link_libraries(nexforge_editor_document PUBLIC nexforge::scene)
nexforge_configure_target(nexforge_editor_document)
