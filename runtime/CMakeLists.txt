# The part of an exported game that is neither engine nor scripts: its window, its
# full screen and the pause. cmake/Standalone.cmake uses this, and not the editor.
add_library(runtime OBJECT
    src/game.cpp
    src/main.cpp
    src/program.cpp
    src/screen.cpp)
target_link_libraries(runtime PRIVATE engine raylib)
if(APPLE)
    target_link_libraries(runtime PUBLIC objc) # for the full screen of macOS
endif()
engine_configure_target(runtime)
