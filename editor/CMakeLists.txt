add_executable(editor
    src/editor.cpp
    src/fly_camera.cpp
    src/hierarchy_panel.cpp
    src/inspector_panel.cpp
    src/look_panel.cpp
    src/main.cpp
    src/test_assets.cpp)
target_link_libraries(editor PRIVATE engine imgui raylib)
engine_configure_target(editor)

# Building the editor also builds the sample game it opens.
add_dependencies(editor sandbox)
target_compile_definitions(editor PRIVATE
    DEFAULT_GAME_LIBRARY="sandbox${CMAKE_SHARED_LIBRARY_SUFFIX}"
    DEFAULT_SCENE="${PROJECT_SOURCE_DIR}/projects/sandbox/scenes/test_room.scene")
