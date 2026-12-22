# Settings shared by all of our own code (not the downloaded libraries).
function(engine_configure_target target)
    if(MSVC)
        # REGISTER_SCRIPT needs the modern preprocessor.
        target_compile_options(${target} PRIVATE
            /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor)
        # Do not warn about standard functions that Microsoft would replace with
        # its own versions, which exist only on Windows.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    # Hide everything that is not marked for export. Windows always works this
    # way, so a forgotten ENGINE_API fails on the Mac too, not only on the PC.
    # Reloading depends on it as well: macOS may otherwise reuse functions from
    # the old game library after the new one is loaded.
    set_target_properties(${target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
endfunction()

# Builds the game library of a project, which the editor can load while it is
# running. Without a list of files, it takes every .cpp in the scripts folder.
#   engine_add_game(game)
function(engine_add_game target)
    set(sources ${ARGN})
    if(NOT sources)
        # CONFIGURE_DEPENDS looks again on every build, so new files are found.
        file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/scripts/*.cpp")
    endif()
    add_library(${target} MODULE ${sources}
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../engine/game/game_entry.cpp")
    target_link_libraries(${target} PRIVATE engine)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        # The editor looks for it here, whichever build tool made it.
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
        PREFIX ""
        SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    engine_configure_target(${target})
    # OnInteract(Entity player) does not have to use its parameter.
    if(MSVC)
        # /MP compiles several files at the same time.
        target_compile_options(${target} PRIVATE /MP /wd4100)
    else()
        target_compile_options(${target} PRIVATE -Wno-unused-parameter)
    endif()
endfunction()
