#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <random>
#include <string>

#include "engine/game_module.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

float TargetX(World& world) {
    return world.Get<Transform>(world.Find("Target")).position.x;
}

void StartAndUpdate(GameModule& module, World& world, int updates) {
    module.GetGame()->OnStart(world);
    for (int i = 0; i < updates; ++i) {
        module.GetGame()->OnUpdate(world, 1.0f / 60.0f);
    }
}

} // namespace

TEST_CASE("a separately built game library changes an entity") {
    World world;
    world.CreateEntity("Target");
    GameModule module;
    std::string error;

    REQUIRE_MESSAGE(module.Load(TEST_GAME_V1, error), error);
    StartAndUpdate(module, world, 3);

    CHECK(TargetX(world) == 3.0f);
}

TEST_CASE("restarting makes a new game object") {
    World world;
    world.CreateEntity("Target");
    GameModule module;
    std::string error;
    module.RestartGame(); // nothing loaded yet
    CHECK(module.GetGame() == nullptr);
    REQUIRE_MESSAGE(module.Load(TEST_GAME_V1, error), error);
    StartAndUpdate(module, world, 3);

    module.RestartGame();

    // Only OnStart tells a game object which entity to move, so a new one does
    // nothing yet.
    REQUIRE(module.GetGame() != nullptr);
    module.GetGame()->OnUpdate(world, 1.0f / 60.0f);
    CHECK(TargetX(world) == 3.0f);
    StartAndUpdate(module, world, 1);
    CHECK(TargetX(world) == 4.0f);
}

TEST_CASE("the world still works after the game library is unloaded") {
    World world;
    world.CreateEntity("Target");
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(TEST_GAME_V1, error), error);
    StartAndUpdate(module, world, 1);

    module.Unload();

    CHECK(module.GetGame() == nullptr);
    CHECK(TargetX(world) == 1.0f);
    const Entity extra = world.CreateEntity("Extra");
    world.DestroyEntity(extra);
    CHECK(world.Find("Extra") == kNoEntity);
}

TEST_CASE("reloading runs the new code after the file is replaced") {
    // Copies the real workflow: the compiler overwrites the library while the
    // editor still has it loaded.
    // The folder name is random so that two test runs at once do not collide.
    const fs::path folder = fs::temp_directory_path() /
                            ("dither-tests-" + std::to_string(std::random_device{}()));
    fs::create_directories(folder);
    const fs::path library = folder / fs::path(TEST_GAME_V1).filename();
    fs::copy_file(TEST_GAME_V1, library, fs::copy_options::overwrite_existing);

    World world;
    world.CreateEntity("Target");
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(library, error), error);
    StartAndUpdate(module, world, 1);
    CHECK(TargetX(world) == 1.0f);
    CHECK_FALSE(module.HasNewBuild());

    fs::copy_file(TEST_GAME_V2, library, fs::copy_options::overwrite_existing);
    fs::last_write_time(library, fs::file_time_type::clock::now() + std::chrono::seconds(5));
    CHECK(module.HasNewBuild());

    REQUIRE_MESSAGE(module.Load(library, error), error);
    StartAndUpdate(module, world, 1);
    CHECK(TargetX(world) == 11.0f);
    CHECK_FALSE(module.HasNewBuild());

    module.Unload();
    fs::remove_all(folder);
}

TEST_CASE("bad libraries give an error instead of crashing") {
    GameModule module;
    std::string error;

    SUBCASE("missing file") {
        CHECK_FALSE(module.Load("does-not-exist.library", error));
        CHECK(error.find("Cannot find") != std::string::npos);
    }
    SUBCASE("a library that is not a game") {
        CHECK_FALSE(module.Load(TEST_NOT_A_GAME, error));
        CHECK(error.find("ENGINE_GAME") != std::string::npos);
    }
    SUBCASE("a game built for another engine version") {
        CHECK_FALSE(module.Load(TEST_OLD_GAME, error));
        CHECK(error.find("Rebuild") != std::string::npos);
    }
    CHECK(module.GetGame() == nullptr);
}
