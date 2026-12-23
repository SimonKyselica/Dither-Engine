# Everything except main.cpp is a library, so that editor_tests can use it too.
add_library(editor_ui STATIC
    src/assets.cpp
    src/background_process.cpp
    src/console.cpp
    src/console_panel.cpp
    src/drag_and_drop.cpp
    src/editor.cpp
    src/editor_ui.cpp
    src/export_game.cpp
    src/fields.cpp
    src/file_view.cpp
    src/fly_camera.cpp
    src/folder_dialog.cpp
    src/game_build.cpp
    src/game_input.cpp
    src/hierarchy_panel.cpp
    src/history.cpp
    src/icon_files.cpp
    src/input_panel.cpp
    src/inspector_panel.cpp
    src/look_panel.cpp
    src/menu_bar.cpp
    src/mouse_lock.cpp
    src/objects.cpp
    src/place_in_tree.cpp
    src/project_panel.cpp
    src/projects.cpp
    src/scene_overlay.cpp
    src/scene_panel.cpp
    src/sounds.cpp)
target_include_directories(editor_ui PUBLIC src)
target_link_libraries(editor_ui PUBLIC engine imgui raylib)
engine_configure_target(editor_ui)
find_package(Threads REQUIRED)
target_link_libraries(editor_ui PRIVATE Threads::Threads)

# The Build button builds games with the same tools as the editor itself. Visual
# Studio finds its compiler alone, all others are told which one it was.
set(make_program "")
set(compiler "")
if(NOT CMAKE_GENERATOR MATCHES "Visual Studio")
    set(make_program "${CMAKE_MAKE_PROGRAM}")
    set(compiler "${CMAKE_CXX_COMPILER}")
endif()
get_property(several_configs GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
set(needs_type true)
if(several_configs)
    set(needs_type false)
endif()
string(TOLOWER "${CMAKE_SYSTEM_NAME}" system_name)
string(REPLACE "darwin" "mac" system_name "${system_name}")
target_compile_definitions(editor_ui PRIVATE
    BUILD_SYSTEM_NAME="${system_name}"
    BUILD_CONFIG="$<CONFIG>"
    BUILD_LIBRARY_ENDING="${CMAKE_SHARED_LIBRARY_SUFFIX}"
    BUILD_PROGRAM_ENDING="${CMAKE_EXECUTABLE_SUFFIX}"
    BUILD_CMAKE="${CMAKE_COMMAND}"
    BUILD_GENERATOR="${CMAKE_GENERATOR}"
    BUILD_NEEDS_TYPE=${needs_type}
    BUILD_GENERATOR_PLATFORM="${CMAKE_GENERATOR_PLATFORM}"
    BUILD_GENERATOR_INSTANCE="${CMAKE_GENERATOR_INSTANCE}"
    BUILD_MAKE_PROGRAM="${make_program}"
    BUILD_COMPILER="${compiler}"
    BUILD_ENGINE_PACKAGE="${GAME_PACKAGE_FOLDER}"
    BUILD_STANDALONE_PACKAGE="${GAME_STANDALONE_FOLDER}"
    BUILD_ENGINE_LIBRARY="$<TARGET_FILE:engine>"
    TEMPLATE_FOLDER="${PROJECT_SOURCE_DIR}/templates/new_project")

add_executable(editor src/main.cpp)
target_link_libraries(editor PRIVATE editor_ui)
engine_configure_target(editor)

target_compile_definitions(editor PRIVATE DEFAULT_PROJECT="${PROJECT_SOURCE_DIR}/projects/sandbox")
