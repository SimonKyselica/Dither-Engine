# Stops right away with a clear message when the compiler is too old. Otherwise
# the build fails much later, with a long list of errors that explain nothing.
#
# 1930 is the first compiler of Visual Studio 2022, the oldest that GitHub tests.
if(MSVC AND MSVC_VERSION LESS 1930)
    message(FATAL_ERROR
        "Dither Engine needs Visual Studio 2022 or newer, because it uses C++20.\n"
        "CMake found an older compiler: ${CMAKE_CXX_COMPILER}\n"
        "Install the newer version as README.md explains. The old one can stay. "
        "Then delete the folder build/windows, because it remembers the old "
        "compiler, and run this command again.")
endif()
