# Every library is downloaded at a fixed version, so all computers build the
# same thing. raylib, rlImGui and ImGui must be upgraded together: rlImGui's
# Raylib_6_0 tag is made for exactly these two versions.
#
# These are archives and not Git clones because raylib's Git history is large.
# The checksum stops the build if a download is ever different.
include(FetchContent)

set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)

FetchContent_Declare(raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/6.0.tar.gz
    URL_HASH SHA256=2b3ee1e2120c7a0796b33062c7e9a694dd8a8caa56a96319ac8c8ecf54a90d0b
    SYSTEM)
FetchContent_Declare(entt
    URL https://github.com/skypjack/entt/archive/refs/tags/v4.0.0.tar.gz
    URL_HASH SHA256=32a2ff2c72cb047dfd57306006ef238820b70da7c6ce4e7e8a507ac63365212e
    SYSTEM)
FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
    URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
    SYSTEM)
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    SYSTEM)
FetchContent_Declare(tinyobjloader
    URL https://github.com/tinyobjloader/tinyobjloader/archive/refs/tags/v2.0.0rc13.tar.gz
    URL_HASH SHA256=0feb92b838f8ce4aa6eb0ccc32dff30cb64a891e0ec3bde837fca49c78d44334
    # Only its header is needed. A folder without a CMake file skips the rest.
    SOURCE_SUBDIR cmake)
FetchContent_Declare(jolt
    URL https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v5.7.0.tar.gz
    URL_HASH SHA256=9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc
    SOURCE_SUBDIR Build
    SYSTEM)
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.7-docking.tar.gz
    URL_HASH SHA256=2c58e28c957497eba0ed01c48a0bc5f118ec5f10a1c3721ba9436253a623bd72)
FetchContent_Declare(rlimgui
    URL https://github.com/raylib-extras/rlImGui/archive/refs/tags/Raylib_6_0.tar.gz
    URL_HASH SHA256=2d2385f42595ca1f5fd10434c1d34b4392994ba28105454ab88bc808a9bafd33)
FetchContent_Declare(imguizmo
    URL https://github.com/CedricGuillemet/ImGuizmo/archive/refs/tags/1.10.tar.gz
    URL_HASH SHA256=a467155ee60a262430478a06c6534ab56fe62b053b896308581f5aa7057f5094
    # Its own CMake file would look for another copy of ImGui. Pointing to a
    # folder without one skips it.
    SOURCE_SUBDIR src)

# raylib keeps global state (the window, the current shader and so on), so the
# whole program must share a single copy. That is why it is a shared library. An
# exported game is only one program (see Standalone.cmake), so there it is a part of it.
if(NOT ENGINE_STANDALONE)
    set(BUILD_SHARED_LIBS ON)
endif()
FetchContent_MakeAvailable(raylib)
set(BUILD_SHARED_LIBS OFF)
if(ENGINE_STANDALONE)
    # The engine reads models itself, with its own copy of the same small library. One
    # program cannot contain that twice.
    target_compile_definitions(raylib PRIVATE SUPPORT_FILEFORMAT_GLTF=0)
endif()

# Jolt becomes a part of the engine library. Everything it can do besides plain
# physics is switched off: drawing, profiling, its own file format, and running on
# the graphics card. Without AVX it also works on older PCs, and games for a PS1 look
# have no need for the extra speed.
foreach(option
        INTERPROCEDURAL_OPTIMIZATION ENABLE_ALL_WARNINGS ENABLE_INSTALL ENABLE_OBJECT_STREAM
        GENERATE_DEBUG_SYMBOLS FLOATING_POINT_EXCEPTIONS_ENABLED
        DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE
        USE_STATIC_MSVC_RUNTIME_LIBRARY
        USE_AVX USE_AVX2 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD
        JPH_USE_DX12 JPH_USE_VK JPH_USE_MTL JPH_USE_CPU_COMPUTE)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
if(ENGINE_STANDALONE)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY ON CACHE BOOL "" FORCE)
endif()
# Our classes that extend Jolt's need this, because the engine is built with it too.
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(entt json tinyobjloader jolt)
if(ENGINE_STANDALONE)
    return() # the rest is for the editor and the tests
endif()
FetchContent_MakeAvailable(doctest imgui rlimgui imguizmo)

# ImGui and its helpers are built here as one library. Only the editor uses it.
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${rlimgui_SOURCE_DIR}/rlImGui.cpp
    ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp
    ${PROJECT_SOURCE_DIR}/editor/src/ui_test_hooks.cpp)
target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp ${rlimgui_SOURCE_DIR}
    ${imguizmo_SOURCE_DIR}/src)
target_compile_features(imgui PUBLIC cxx_std_20)
# The second setting reports drawn items to ui_test_hooks.cpp, for automatic tests.
target_compile_definitions(imgui PUBLIC NO_FONT_AWESOME IMGUI_ENABLE_TEST_ENGINE)
target_link_libraries(imgui PUBLIC raylib)
