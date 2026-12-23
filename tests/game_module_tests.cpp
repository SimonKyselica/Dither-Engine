#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <random>
#include <string>

#include "engine/game_module.h"
#include "engine/input.h"
#include "engine/script_runner.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

float TargetX(World& world) {
    return world.Get<Transform>(world.Find("Target")).position.x;
}

void AddMover(World& world) {
    world.Add<Scripts>(world.CreateEntity("Target")).list.push_back({"Mover", {}});
}

void Play(const GameModule& module, World& world, int updates) {
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, module.Scripts());
    for (int i = 0; i < updates; ++i) {
        scripts.Update(1.0f / 60.0f);
    }
}

} // namespace

TEST_CASE("a separately built game library changes an entity") {
    World world;
    AddMover(world);
    GameModule module;
    std::string error;

    REQUIRE_MESSAGE(module.Load(TEST_GAME_V1, error), error);
    CHECK(module.IsLoaded());
    REQUIRE(module.Scripts().size() == 2);
    CHECK(module.FindScript("Mover") == &module.Scripts()[0]);
    CHECK(module.FindScript("Nothing") == nullptr);
    CHECK(fs::path(module.Scripts()[0].file).filename() == "test_game.cpp");
    Play(module, world, 3);
    CHECK(TargetX(world) == 3.0f);
}

TEST_CASE("the world still works after the game library is unloaded") {
    World world;
    AddMover(world);
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(TEST_GAME_V1, error), error);
    Play(module, world, 1);

    module.Unload();

    CHECK_FALSE(module.IsLoaded());
    CHECK(module.Scripts().empty());
    CHECK(TargetX(world) == 1.0f);
    CHECK(world.Get<Scripts>(world.Find("Target")).list.size() == 1);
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
    AddMover(world);
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(library, error), error);
    Play(module, world, 1);
    CHECK(TargetX(world) == 1.0f);
    CHECK_FALSE(module.HasNewBuild());

    fs::copy_file(TEST_GAME_V2, library, fs::copy_options::overwrite_existing);
    fs::last_write_time(library, fs::file_time_type::clock::now() + std::chrono::seconds(5));
    CHECK(module.HasNewBuild());

    REQUIRE_MESSAGE(module.Load(library, error), error);
    Play(module, world, 1);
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
        CHECK(error.find("not a game library") != std::string::npos);
    }
    SUBCASE("a game built for another engine version") {
        CHECK_FALSE(module.Load(TEST_OLD_GAME, error));
        CHECK(error.find("Build it again") != std::string::npos);
    }
    CHECK_FALSE(module.IsLoaded());
}
