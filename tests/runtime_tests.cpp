// Plays a small game the way an exported one does, with a pretended keyboard. This
// needs a graphics card.

#include <doctest/doctest.h>

#include <filesystem>
#include <random>
#include <string>

#include "engine/files.h"
#include "engine/pack.h"
#include "engine/script.h"
#include "raylib.h"

#include "game.h"
#include "screen.h"
#include "wav.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

int clockTicks = 0;

class Clock : public Script {
public:
    void OnUpdate(float) override { ++clockTicks; }
};
REGISTER_SCRIPT(Clock);

bool isRadioOn = false;

class Radio : public Script {
public:
    void OnUpdate(float) override { isRadioOn = TryGet<engine::Sound>()->playing; }
};
REGISTER_SCRIPT(Radio);

// raylib can play back recorded keys, and does not mind if nobody pressed them.
void SetKey(int key, bool down) {
    constexpr unsigned int kKeyUp = 1;
    constexpr unsigned int kKeyDown = 2;
    PlayAutomationEvent({0, down ? kKeyDown : kKeyUp, {key, 0, 0, 0}});
}

struct PackedGame {
    fs::path folder = fs::temp_directory_path() /
                      ("dither-runtime-" + std::to_string(std::random_device{}()));
    GameFiles files;

    explicit PackedGame(const std::string& scene) {
        std::string error;
        REQUIRE_MESSAGE(WriteWholeFile(folder / "scene", scene, error), error);
        const fs::path pack = folder / "game.data";
        REQUIRE_MESSAGE(WriteWholeFile(folder / "sound", Wav({0.5f}, 0.5f), error), error);
        REQUIRE_MESSAGE(WritePack(pack, {{"scenes/a.scene", folder / "scene"},
                                         {"sounds/hum.wav", folder / "sound"}}, error), error);
        files.folder = "game";
        REQUIRE_MESSAGE(OpenPack(pack, files.folder, error), error);
        files.project.startScene = "scenes/a.scene";
        files.scripts = detail::GameScripts();
        REQUIRE_MESSAGE(PrepareScripts(files.scripts, error), error);
    }
    ~PackedGame() {
        ClosePack();
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
};

} // namespace

TEST_CASE("an exported game runs until somebody pauses it") {
    World world;
    const Entity camera = world.CreateEntity("Camera");
    world.Add<engine::Camera>(camera);
    world.Add<Scripts>(camera).list.push_back({"Clock", {}});
    const PackedGame packed(SceneToText(world));

    Game game(packed.files);
    REQUIRE(game.Start() == "");
    clockTicks = 0;
    const auto frames = [&game](int count) {
        for (int i = 0; i < count; ++i) {
            game.Frame(1.0f / 60.0f);
        }
    };
    frames(5);
    CHECK(clockTicks == 5);
    SetKey(KEY_ESCAPE, true);
    frames(1);
    SetKey(KEY_ESCAPE, false);
    frames(5);
    CHECK(clockTicks == 5);
    CHECK_FALSE(game.WantsToQuit());
}

TEST_CASE("an exported game plays its own sounds, but not during a pause") {
    World world;
    const Entity radio = world.CreateEntity("Radio");
    world.Add<engine::Camera>(radio);
    world.Add(radio, engine::Sound{.file = Asset("sounds/hum.wav"), .loop = false});
    world.Add<Scripts>(radio).list.push_back({"Radio", {}});
    const PackedGame packed(SceneToText(world));

    Game game(packed.files);
    REQUIRE(game.Start() == "");
    const auto frames = [&game](int count) {
        for (int i = 0; i < count; ++i) {
            game.Frame(1.0f / 60.0f);
        }
    };
    frames(20);
    CHECK(isRadioOn);
    SetKey(KEY_ESCAPE, true);
    frames(1);
    SetKey(KEY_ESCAPE, false);
    frames(60);
    SetKey(KEY_ESCAPE, true);
    frames(1);
    SetKey(KEY_ESCAPE, false);
    frames(4);
    CHECK(isRadioOn); // it lasts for 30 frames, and the pause did not count
    frames(20);
    CHECK_FALSE(isRadioOn);
}

TEST_CASE("an exported game says why it cannot start") {
    const PackedGame damaged("{ this is no scene");
    Game game(damaged.files);
    CHECK(game.Start().starts_with("scenes/a.scene: "));
}

TEST_CASE("the picture fills the screen in whole steps") {
    RenderSettings look; // 320 x 240
    const auto place = [&look](int width, int height) {
        const PicturePlace found = PlacePicture(look, width, height);
        return std::vector<int>{found.left, found.top, found.width, found.height};
    };
    CHECK(place(1920, 1080) == std::vector<int>{320, 60, 1280, 960});
    CHECK(place(960, 720) == std::vector<int>{0, 0, 960, 720});
    CHECK(place(160, 200) == std::vector<int>{0, 40, 160, 120}); // never cut off
    look.lowResolution = false;
    CHECK(place(1920, 1080) == std::vector<int>{0, 0, 1920, 1080});
}
