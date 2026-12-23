# A part of the program in an exported game, and a library of its own otherwise.
set(kind SHARED)
if(ENGINE_STANDALONE)
    set(kind STATIC)
endif()
add_library(engine ${kind}
    src/animation.cpp
    src/asset_id.cpp
    src/asset_library.cpp
    src/audio/audio.cpp
    src/audio/speakers.cpp
    src/basic_shapes.cpp
    src/camera_view.cpp
    src/component_types.cpp
    src/files.cpp
    src/game_module.cpp
    src/image.cpp
    src/import/gltf.cpp
    src/import/gltf_animation.cpp
    src/import/model.cpp
    src/import/obj.cpp
    src/input.cpp
    src/input_devices.cpp
    src/json_text.cpp
    src/log.cpp
    src/matrix.cpp
    src/mesh.cpp
    src/mouse_lock.cpp
    src/pack.cpp
    src/physics/physics.cpp
    src/physics/shapes.cpp
    src/prefab.cpp
    src/project.cpp
    src/render/renderer.cpp
    src/scene_file.cpp
    src/script_runner.cpp
    src/script_type.cpp
    src/third_party.cpp
    src/world.cpp)

target_include_directories(engine PUBLIC include PRIVATE src)
# For the two header-only libraries in raylib's "external" folder, and for the
# .obj reader. SYSTEM hides warnings about code that is not ours.
target_include_directories(engine SYSTEM PRIVATE
    ${raylib_SOURCE_DIR}/src ${tinyobjloader_SOURCE_DIR})
target_compile_definitions(engine PRIVATE ENGINE_BUILDING)
if(ENGINE_STANDALONE)
    target_compile_definitions(engine PUBLIC ENGINE_STATIC)
endif()
target_link_libraries(engine PUBLIC EnTT::EnTT PRIVATE raylib Jolt nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})
engine_configure_target(engine)
