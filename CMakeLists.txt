cmake_minimum_required(VERSION 3.28)
project(DitherEngine VERSION 0.1.0 LANGUAGES C CXX)

include(cmake/CheckCompiler.cmake)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Programs and libraries all go in one folder. Windows looks for a program's
# DLLs beside the program, so this lets the editor start without extra setup.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

enable_testing()

include(cmake/Dependencies.cmake)
include(cmake/EngineTargets.cmake)

add_subdirectory(engine)
add_subdirectory(editor)
add_subdirectory(projects/sandbox)
add_subdirectory(tests)
