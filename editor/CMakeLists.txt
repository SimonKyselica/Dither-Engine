add_executable(editor src/main.cpp)
target_link_libraries(editor PRIVATE engine imgui raylib)
engine_configure_target(editor)

# Building the editor also builds the sample game it opens.
add_dependencies(editor sandbox)
target_compile_definitions(editor PRIVATE
    DEFAULT_GAME_LIBRARY="sandbox${CMAKE_SHARED_LIBRARY_SUFFIX}")
