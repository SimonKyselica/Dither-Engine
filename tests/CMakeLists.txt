# Small game libraries for the loader to work on. The two versions share one
# source file, which copies what happens when you edit your code and rebuild.
engine_add_game(test_game_v1 test_game.cpp)
target_compile_definitions(test_game_v1 PRIVATE TEST_STEP=1.0f)
engine_add_game(test_game_v2 test_game.cpp)
target_compile_definitions(test_game_v2 PRIVATE TEST_STEP=10.0f)
# These two are not made with engine_add_game, because they must be wrong.
foreach(name not_a_game old_game)
    add_library(test_${name} MODULE ${name}.cpp)
    target_link_libraries(test_${name} PRIVATE engine)
    engine_configure_target(test_${name})
endforeach()

add_executable(engine_tests
    main.cpp
    # Lets the tests have scripts of their own, like a game.
    ${PROJECT_SOURCE_DIR}/engine/game/game_entry.cpp
    animation_tests.cpp
    audio_tests.cpp
    game_module_tests.cpp
    image_tests.cpp
    import_tests.cpp
    input_tests.cpp
    pack_tests.cpp
    physics_tests.cpp
    prefab_tests.cpp
    scene_file_tests.cpp
    scene_math_tests.cpp
    script_tests.cpp
    world_tests.cpp)
# Lets the tests reach a few small headers that games cannot use.
target_include_directories(engine_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
target_link_libraries(engine_tests PRIVATE engine doctest::doctest)
target_compile_definitions(engine_tests PRIVATE
    SANDBOX_SCENE="${PROJECT_SOURCE_DIR}/projects/sandbox/scenes/test_room.scene"
    TEST_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets"
    TEST_GAME_V1="$<TARGET_FILE:test_game_v1>"
    TEST_GAME_V2="$<TARGET_FILE:test_game_v2>"
    TEST_NOT_A_GAME="$<TARGET_FILE:test_not_a_game>"
    TEST_OLD_GAME="$<TARGET_FILE:test_old_game>")
add_dependencies(engine_tests test_game_v1 test_game_v2 test_not_a_game test_old_game)
engine_configure_target(engine_tests)

add_test(NAME engine_tests COMMAND engine_tests)

# Uses the real compiler, so it takes some seconds.
add_executable(project_tests main.cpp project_tests.cpp)
target_link_libraries(project_tests PRIVATE editor_ui doctest::doctest)
target_compile_definitions(project_tests PRIVATE
    CMAKE="${CMAKE_COMMAND}"
    SANDBOX="${PROJECT_SOURCE_DIR}/projects/sandbox"
    NEW_PROJECT="${PROJECT_SOURCE_DIR}/templates/new_project")
engine_configure_target(project_tests)
add_test(NAME project_tests COMMAND project_tests)

# Needs a graphics card. Leave it out with: ctest --label-exclude gpu
add_executable(render_tests
    asset_library_tests.cpp
    doctest_implementation.cpp
    render_tests.cpp
    runtime_tests.cpp
    ${PROJECT_SOURCE_DIR}/engine/game/game_entry.cpp
    ${PROJECT_SOURCE_DIR}/runtime/src/game.cpp
    ${PROJECT_SOURCE_DIR}/runtime/src/screen.cpp)
target_include_directories(render_tests PRIVATE ${PROJECT_SOURCE_DIR}/runtime/src)
target_link_libraries(render_tests PRIVATE engine raylib doctest::doctest)
if(APPLE)
    target_link_libraries(render_tests PRIVATE objc)
endif()
target_compile_definitions(render_tests PRIVATE
    TEST_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets")
engine_configure_target(render_tests)
add_test(NAME render_tests COMMAND render_tests)
set_tests_properties(render_tests PROPERTIES LABELS gpu)

add_executable(editor_tests doctest_implementation.cpp editor_tests.cpp)
target_link_libraries(editor_tests PRIVATE editor_ui doctest::doctest)
target_compile_definitions(editor_tests PRIVATE
    TEST_GAME="$<TARGET_FILE:test_game_v1>"
    TEST_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets")
add_dependencies(editor_tests test_game_v1)
engine_configure_target(editor_tests)
add_test(NAME editor_tests COMMAND editor_tests)
set_tests_properties(editor_tests PROPERTIES LABELS gpu)
