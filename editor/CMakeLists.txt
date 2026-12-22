add_executable(editor
    src/fly_camera.cpp
    src/look_panel.cpp
    src/main.cpp
    src/test_room.cpp)
target_link_libraries(editor PRIVATE engine imgui raylib)
engine_configure_target(editor)

# Building the editor also builds the sample game it opens.
add_dependencies(editor sandbox)
target_compile_definitions(editor PRIVATE
    DEFAULT_GAME_LIBRARY="sandbox${CMAKE_SHARED_LIBRARY_SUFFIX}")
