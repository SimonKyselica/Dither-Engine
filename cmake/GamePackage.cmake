# Lets game projects anywhere on the computer use this build of the engine. They
# say find_package(DitherEngine), and the editor tells CMake to look in the folder
# "package" that is written here.
set(GAME_PACKAGE_FOLDER "${CMAKE_BINARY_DIR}/package")

# Where the finished library is, separately for Debug and Release.
set(library_details "    IMPORTED_LOCATION_$<UPPER_CASE:$<CONFIG>> [[$<TARGET_FILE:engine>]]\n")
if(WIN32)
    string(APPEND library_details
        "    IMPORTED_IMPLIB_$<UPPER_CASE:$<CONFIG>> [[$<TARGET_LINKER_FILE:engine>]]\n")
else()
    string(APPEND library_details
        "    IMPORTED_SONAME_$<UPPER_CASE:$<CONFIG>> [[@rpath/$<TARGET_SONAME_FILE_NAME:engine>]]\n")
endif()
file(GENERATE OUTPUT "${GAME_PACKAGE_FOLDER}/engine-$<CONFIG>.cmake" CONTENT
"set_property(TARGET engine APPEND PROPERTY IMPORTED_CONFIGURATIONS $<UPPER_CASE:$<CONFIG>>)
set_target_properties(engine PROPERTIES
${library_details})
")

file(GENERATE OUTPUT "${GAME_PACKAGE_FOLDER}/DitherEngineConfig.cmake" CONTENT
"# Written by cmake/GamePackage.cmake.
if(NOT TARGET engine)
    add_library(engine SHARED IMPORTED GLOBAL)
    target_include_directories(engine INTERFACE [[${PROJECT_SOURCE_DIR}/engine/include]])
    # SYSTEM hides warnings about code that is not ours.
    target_include_directories(engine SYSTEM INTERFACE
        [[$<TARGET_PROPERTY:EnTT::EnTT,INTERFACE_INCLUDE_DIRECTORIES>]])
    file(GLOB builds \"\${CMAKE_CURRENT_LIST_DIR}/engine-*.cmake\")
    foreach(build IN LISTS builds)
        include(\"\${build}\")
    endforeach()
endif()

# Code editors read this file to complete names and to find mistakes.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include([[${PROJECT_SOURCE_DIR}/cmake/EngineTargets.cmake]])
")

# The same for exported games. They build the engine again, from its code, and use the
# libraries that were already downloaded for the editor.
set(GAME_STANDALONE_FOLDER "${CMAKE_BINARY_DIR}/standalone")
set(library_folders "set(LIBRARIES_FOLDER [[${FETCHCONTENT_BASE_DIR}]])\n")
foreach(library raylib entt json tinyobjloader jolt)
    string(TOUPPER "${library}" name)
    string(APPEND library_folders
        "set(FETCHCONTENT_SOURCE_DIR_${name} [[${${library}_SOURCE_DIR}]])\n")
endforeach()
file(WRITE "${GAME_STANDALONE_FOLDER}/DitherEngineConfig.cmake"
"# Written by cmake/GamePackage.cmake.
${library_folders}include([[${PROJECT_SOURCE_DIR}/cmake/Standalone.cmake]])
")
