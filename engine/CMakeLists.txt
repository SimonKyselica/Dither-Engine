add_library(engine SHARED
    src/game_module.cpp
    src/world.cpp)

target_include_directories(engine PUBLIC include)
target_compile_definitions(engine PRIVATE ENGINE_BUILDING)
target_link_libraries(engine PUBLIC EnTT::EnTT PRIVATE ${CMAKE_DL_LIBS})
engine_configure_target(engine)
