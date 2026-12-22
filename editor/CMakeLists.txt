# Everything except main.cpp is a library, so that editor_tests can use it too.
add_library(editor_ui STATIC
    src/assets.cpp
    src/console.cpp
    src/console_panel.cpp
    src/drag_and_drop.cpp
    src/editor.cpp
    src/editor_ui.cpp
    src/fields.cpp
    src/file_view.cpp
    src/fly_camera.cpp
    src/hierarchy_panel.cpp
    src/history.cpp
    src/inspector_panel.cpp
    src/look_panel.cpp
    src/menu_bar.cpp
    src/objects.cpp
    src/place_in_tree.cpp
    src/project_panel.cpp
    src/scene_overlay.cpp
    src/scene_panel.cpp)
target_include_directories(editor_ui PUBLIC src)
target_link_libraries(editor_ui PUBLIC engine imgui raylib)
engine_configure_target(editor_ui)

add_executable(editor src/main.cpp)
target_link_libraries(editor PRIVATE editor_ui)
engine_configure_target(editor)

# Building the editor also builds the sample game it opens.
add_dependencies(editor sandbox)
target_compile_definitions(editor PRIVATE
    DEFAULT_GAME_LIBRARY="sandbox${CMAKE_SHARED_LIBRARY_SUFFIX}"
    DEFAULT_PROJECT="${PROJECT_SOURCE_DIR}/projects/sandbox")
