# Settings shared by all of our own code (not the downloaded libraries).
function(engine_configure_target target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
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

# Builds a game library that the editor can load while it is running.
#   engine_add_game(my_game src/a.cpp src/b.cpp)
function(engine_add_game target)
    add_library(${target} MODULE ${ARGN})
    target_link_libraries(${target} PRIVATE engine)
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    engine_configure_target(${target})
endfunction()
