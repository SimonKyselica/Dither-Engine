add_library(engine SHARED
    src/asset_id.cpp
    src/basic_shapes.cpp
    src/camera_view.cpp
    src/component_types.cpp
    src/game_module.cpp
    src/image.cpp
    src/log.cpp
    src/matrix.cpp
    src/mesh.cpp
    src/render/renderer.cpp
    src/scene_file.cpp
    src/world.cpp)

target_include_directories(engine PUBLIC include PRIVATE src)
target_compile_definitions(engine PRIVATE ENGINE_BUILDING)
target_link_libraries(engine PUBLIC EnTT::EnTT PRIVATE raylib nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})
engine_configure_target(engine)
