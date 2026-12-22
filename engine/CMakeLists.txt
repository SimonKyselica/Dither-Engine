add_library(engine SHARED
    src/game_module.cpp
    src/image.cpp
    src/mesh.cpp
    src/render/renderer.cpp
    src/world.cpp)

target_include_directories(engine PUBLIC include PRIVATE src)
target_compile_definitions(engine PRIVATE ENGINE_BUILDING)
target_link_libraries(engine PUBLIC EnTT::EnTT PRIVATE raylib ${CMAKE_DL_LIBS})
engine_configure_target(engine)
