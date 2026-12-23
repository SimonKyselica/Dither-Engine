# Makes a game that runs without the editor. File > Export game... builds the same
# CMakeLists.txt of a project a second time, in a folder of its own. This file is what
# find_package(DitherEngine) finds then. The engine, its libraries and the scripts all
# become one program, which needs nothing else on the computer of the player.
#
# GamePackage.cmake writes a small file that says where the downloaded libraries are,
# and includes this one.
include_guard(GLOBAL)
set(ENGINE_STANDALONE ON)

include("${CMAKE_CURRENT_LIST_DIR}/CheckCompiler.cmake")
enable_language(C) # raylib is written in it
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    # Otherwise the player would have to install files from Microsoft first.
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
    add_compile_options(/MP) # several files at the same time
else()
    # Names of files can end up in the program. Leave out where they are on this
    # computer, because that is nobody else's business.
    add_compile_options(
        "-ffile-prefix-map=${CMAKE_SOURCE_DIR}/="
        "-ffile-prefix-map=${CMAKE_BINARY_DIR}/="
        "-ffile-prefix-map=${CMAKE_CURRENT_LIST_DIR}/../="
        "-ffile-prefix-map=${LIBRARIES_FOLDER}/=")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/Dependencies.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/EngineTargets.cmake")
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../engine" "${CMAKE_BINARY_DIR}/engine")
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../runtime" "${CMAKE_BINARY_DIR}/runtime")

# The libraries are free, but most of them ask that their license comes along.
set(licenses "This game uses the libraries below. Thank you to everybody who made them.\n")
function(add_license name file)
    file(READ "${file}" text)
    if(ARGC GREATER 2) # only the part from these words on
        string(FIND "${text}" "${ARGV2}" start REVERSE)
        string(SUBSTRING "${text}" ${start} -1 text)
        string(REPLACE "*/" "" text "${text}")
    endif()
    set(licenses "${licenses}\n\n======== ${name} ========\n\n${text}" PARENT_SCOPE)
endfunction()
add_license("raylib" "${raylib_SOURCE_DIR}/LICENSE")
add_license("GLFW" "${raylib_SOURCE_DIR}/src/external/glfw/LICENSE.md")
add_license("cgltf" "${raylib_SOURCE_DIR}/src/external/cgltf.h" "Copyright (c) 2018")
add_license("EnTT" "${entt_SOURCE_DIR}/LICENSE")
add_license("Jolt Physics" "${jolt_SOURCE_DIR}/LICENSE")
add_license("JSON for Modern C++" "${json_SOURCE_DIR}/LICENSE.MIT")
add_license("tinyobjloader" "${tinyobjloader_SOURCE_DIR}/LICENSE")
file(WRITE "${CMAKE_BINARY_DIR}/licenses.txt" "${licenses}")
