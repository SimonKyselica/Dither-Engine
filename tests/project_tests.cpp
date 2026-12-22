// Builds small games with the real compiler, as the Build button does. This needs
// no graphics card, so GitHub also runs it on Windows.

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "engine/files.h"
#include "engine/game_module.h"
#include "engine/input.h"
#include "engine/path_text.h"
#include "engine/project.h"
#include "engine/scene_file.h"
#include "engine/script_runner.h"

#include "game_build.h"
#include "background_process.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

// The door from PLAN.md, letter for letter.
constexpr const char* kDoor = R"(#include "engine/script.h"
using namespace engine;

class Door : public Script {
public:
    float openAngle = 90.0f;
    float speed = 2.0f;

    void OnInteract(Entity player) override { opening = true; }

    void OnUpdate(float dt) override {
        if (opening)
            transform().RotateTowardsY(openAngle, speed * dt);
    }

private:
    bool opening = false;
};

REGISTER_SCRIPT(Door, openAngle, speed);
)";

// A project in a folder with a difficult name.
struct Game {
    fs::path root = fs::temp_directory_path() /
                    ("dither-project-" + std::to_string(std::random_device{}()));
    fs::path folder = root / fs::path(u8"Tichý dom");

    explicit Game(const fs::path& source) {
        fs::create_directories(folder);
        for (const char* part : {"CMakeLists.txt", "scripts"}) {
            fs::copy(source / part, folder / part, fs::copy_options::recursive);
        }
    }
    ~Game() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    void Write(const char* script, const std::string& text) const {
        std::string error;
        REQUIRE_MESSAGE(WriteWholeFile(folder / "scripts" / script, text, error), error);
    }

    BuildResult Build() const {
        GameBuild build;
        std::string error;
        REQUIRE_MESSAGE(build.Start(folder, error), error);
        CHECK(build.IsRunning());
        for (;;) {
            if (auto result = build.Update()) {
                CHECK_FALSE(build.IsRunning());
                return *result;
            }
            REQUIRE(build.Seconds() < 300.0f);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    std::string Log() const {
        for (const auto& system : fs::directory_iterator(folder / "build")) {
            if (const auto text = ReadWholeFile(system.path() / "last-build.txt")) {
                return *text;
            }
        }
        return "(no log)";
    }
};

std::string AllText(const BuildResult& result) {
    std::string text;
    for (const BuildMessage& message : result.messages) {
        text += message.text + "\n";
    }
    return text;
}

std::vector<BuildMessage> Read(const std::vector<std::string>& lines, bool failed = true) {
    return ReadBuildOutput(lines, "/games/house", failed);
}

} // namespace

TEST_CASE("you write the door from the plan, build it, and tune its speed") {
    const Game game(NEW_PROJECT);
    CHECK(HasCode(game.folder));
    CHECK(IsCodeOutdated(game.folder)); // never built
    game.Write("Door.cpp", kDoor);

    BuildResult result = game.Build();
    REQUIRE_MESSAGE(result.succeeded, game.Log());
    CHECK_MESSAGE(result.messages.empty(), AllText(result)); // no warnings
    CHECK_FALSE(IsCodeOutdated(game.folder));

    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(GameLibraryOf(game.folder), error), error);
    const ScriptType* door = module.FindScript("Door");
    REQUIRE(door != nullptr);
    CHECK(module.FindScript("Spin") != nullptr); // from the template
    CHECK(PathFromText(door->file).filename() == "Door.cpp");
    REQUIRE(door->savedFields.size() == 2);
    CHECK(door->savedFields[1].name == "speed");

    World world;
    const Entity entity = world.CreateEntity("Door");
    ScriptSlot slot{"Door", {}};
    door->savedFields[1].set(&slot, 30.0f); // what the Inspector does
    world.Add<Scripts>(entity).list.push_back(slot);
    {
        Input input;
        ScriptRunner scripts(world, input, module.Scripts());
        scripts.Update(0.1f);
        scripts.Interact(entity, kNoEntity);
        scripts.Update(1.0f);
        CHECK(world.Get<Transform>(entity).rotation.y == doctest::Approx(30.0f));
    }

    // Change the code while the old version is loaded, and build again.
    std::string changed = kDoor;
    changed.replace(changed.find("speed * dt"), 10, "10 * speed * dt");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    game.Write("Door.cpp", changed);
    CHECK(IsCodeOutdated(game.folder));
    result = game.Build();
    REQUIRE_MESSAGE(result.succeeded, game.Log());
    CHECK(module.HasNewBuild());
    REQUIRE_MESSAGE(module.Load(GameLibraryOf(game.folder), error), error);
    world.Get<Transform>(entity) = {};
    {
        Input input;
        ScriptRunner scripts(world, input, module.Scripts());
        scripts.Update(0.1f);
        scripts.Interact(entity, kNoEntity);
        scripts.Update(0.1f);
        CHECK(world.Get<Transform>(entity).rotation.y == doctest::Approx(30.0f));
    }

    // A deleted script disappears, although no other file changed.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    fs::remove(game.folder / "scripts" / "Spin.cpp");
    CHECK(IsCodeOutdated(game.folder));
    result = game.Build();
    REQUIRE_MESSAGE(result.succeeded, game.Log());
    REQUIRE_MESSAGE(module.Load(GameLibraryOf(game.folder), error), error);
    CHECK(module.Scripts().size() == 1);
    module.Unload();
}

TEST_CASE("mistakes in the code say where they are") {
    const Game game(NEW_PROJECT);
    game.Write("Broken.cpp", "#include \"engine/script.h\"\n"
                             "int Twice(int number) {\n"
                             "    return nmuber * 2;\n"
                             "}\n");
    game.Write("BadValue.cpp", "#include \"engine/script.h\"\n"
                               "class BadValue : public engine::Script {\n"
                               "public:\n"
                               "    double size = 1.0;\n"
                               "};\n"
                               "REGISTER_SCRIPT(BadValue, size);\n");
    BuildResult result = game.Build();
    CHECK_FALSE(result.succeeded);
    CHECK(IsCodeOutdated(game.folder));
    bool foundTypo = false;
    bool foundValue = false;
    for (const BuildMessage& message : result.messages) {
        if (message.text.starts_with("scripts/Broken.cpp, line 3:") &&
            message.text.find("nmuber") != std::string::npos) {
            foundTypo = message.level == LogLevel::Error && message.file.filename() == "Broken.cpp";
        }
        // The compiler finds this one inside the engine's own files.
        if (message.text.starts_with("scripts/BadValue.cpp, line 6:") &&
            message.text.find("bool, int, float") != std::string::npos) {
            foundValue = message.file.filename() == "BadValue.cpp";
        }
    }
    CHECK_MESSAGE(foundTypo, AllText(result), game.Log());
    CHECK_MESSAGE(foundValue, AllText(result), game.Log());

    // A function that is declared but not written is only noticed by the linker.
    fs::remove(game.folder / "scripts" / "BadValue.cpp");
    game.Write("Broken.cpp", "int Missing();\nint Twice() { return Missing() * 2; }\n"
                             "int (*keep)() = Twice;\n");
    result = game.Build();
    CHECK_FALSE(result.succeeded);
    CHECK_MESSAGE(AllText(result).find("Missing") != std::string::npos, AllText(result),
                  game.Log());

    std::string error;
    REQUIRE(WriteWholeFile(game.folder / "CMakeLists.txt",
                           "cmake_minimum_required(VERSION 3.28)\nproject(Game LANGUAGES CXX)\n"
                           "message(FATAL_ERROR \"not today\")\n",
                           error));
    result = game.Build();
    CHECK_FALSE(result.succeeded);
    CHECK_MESSAGE(AllText(result).find("not today") != std::string::npos, AllText(result),
                  game.Log());
}

TEST_CASE("the scripts of the sandbox work in its scene") {
    const Game game(SANDBOX);
    const BuildResult result = game.Build();
    REQUIRE_MESSAGE(result.succeeded, game.Log());
    CHECK_MESSAGE(result.messages.empty(), AllText(result));
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(GameLibraryOf(game.folder), error), error);

    // The models are not needed for this, so they may be missing.
    World world;
    REQUIRE(LoadScene(fs::path(SANDBOX) / "scenes" / "test_room.scene", world).Ok());
    world.Add<Scripts>(world.Find("Left door")).list = {{"Door", {{"openAngle", "95.0"}}}};
    world.Add<Scripts>(world.Find("Cube")).list = {{"Spin", {}}};
    for (const Entity entity : world.Roots()) {
        if (const auto* scripts = world.TryGet<Scripts>(entity)) {
            for (const ScriptSlot& slot : scripts->list) {
                CHECK_MESSAGE(module.FindScript(slot.type), slot.type);
            }
        }
    }
    const Entity player = world.Find("Player");
    const Entity door = world.Find("Left door");
    const Entity cube = world.Find("Cube");
    REQUIRE(world.IsValid(player));

    Input input;
    input.actions = DefaultInputActions();
    std::string held;
    const auto frames = [&](ScriptRunner& scripts, int count) {
        for (int i = 0; i < count; ++i) {
            input.Update(
                [&held](ControlId id) {
                    return ControlNames()[static_cast<std::size_t>(id)] == held ? 1.0f : 0.0f;
                },
                0.02f);
            scripts.Update(0.02f);
        }
    };
    {
        ScriptRunner scripts(world, input, module.Scripts());
        frames(scripts, 1);
        CHECK(input.IsMouseLocked());
        CHECK(world.Get<Transform>(cube).rotation.y > 0.0f);

        Transform& place = world.Get<Transform>(player);
        place = {.position = {-0.75f, 1.65f, -2.0f}};
        held = "W";
        frames(scripts, 40); // walks 2 units towards the door
        CHECK(place.position.z == doctest::Approx(-4.0f));
        CHECK(place.position.y == 1.65f);
        held = "E";
        frames(scripts, 60);
        CHECK(world.Get<Transform>(door).rotation.y == 95.0f);
        held = "";
        frames(scripts, 1);
        held = "E";
        frames(scripts, 60);
        CHECK(world.Get<Transform>(door).rotation.y == 0.0f); // closed again
        held = "Mouse X"; // to the right
        frames(scripts, 10);
        CHECK(place.rotation.y < 0.0f);
    }
    module.Unload();
}

TEST_CASE("the template is a complete project") {
    World world;
    const fs::path file = fs::path(NEW_PROJECT) / "scenes" / "start.scene";
    const SceneLoadResult result = LoadScene(file, world);
    CHECK(result.Ok());
    CHECK(result.warnings.empty());
    CHECK(SceneToText(world) == ReadWholeFile(file));
}

TEST_CASE("the settings of the sandbox are written as the editor writes them") {
    const auto text = ReadWholeFile(fs::path(SANDBOX) / kProjectFile);
    REQUIRE(text.has_value());
    Project project;
    std::string error;
    std::vector<std::string> warnings;
    REQUIRE_MESSAGE(ProjectFromText(*text, project, error, warnings), error);
    CHECK(warnings.empty());
    CHECK(ProjectToText(project) == *text);
}

TEST_CASE("messages of the compilers are easy to read") {
    // Apple's compiler.
    auto messages = Read({
        "[1/4] Building CXX object CMakeFiles/game.dir/Debug/scripts/Door.cpp.o",
        "/games/house/scripts/Door.cpp:12:9: error: use of undeclared identifier 'spede'",
        "        spede = 3;",
        "        ^",
        "/games/house/scripts/Door.cpp:20:5: warning: unused variable 'x' [-Wunused-variable]",
        "/engine/include/entt.hpp:1:1: warning: not interesting",
        "1 error generated.",
    });
    REQUIRE(messages.size() == 2);
    CHECK(messages[0].text ==
          "scripts/Door.cpp, line 12: use of undeclared identifier 'spede'");
    CHECK(messages[0].file == "/games/house/scripts/Door.cpp");
    CHECK(messages[1].level == LogLevel::Warning);

    // Visual Studio, which says everything twice.
    const std::string line = "  /games/house/scripts/Door.cpp(12,9): error C2065: 'spede': "
                             "undeclared identifier [C:\\games\\house\\build\\game.vcxproj]";
    messages = Read({line, line,
                     "/games/house/scripts/Door.cpp(7): warning C4189: 'x': never used [C:\\a.vcxproj]",
                     "Door.obj : error LNK2019: unresolved external symbol \"int Missing(void)\" "
                     "referenced in Twice [C:\\games\\house\\build\\game.vcxproj]"});
    REQUIRE(messages.size() == 3);
    CHECK(messages[0].text == "scripts/Door.cpp, line 12: 'spede': undeclared identifier");
    CHECK(messages[1].text == "scripts/Door.cpp, line 7: 'x': never used");
    CHECK(messages[2].text ==
          "LNK2019: unresolved external symbol \"int Missing(void)\" referenced in Twice");

    // Long messages of Visual Studio come in pieces.
    const std::string place = "/games/house/scripts/Door.cpp(114,20): error C2440: ";
    const std::string end = " [C:\\games\\house\\build\\game.vcxproj]";
    messages = Read({place + "'return': cannot convert" + end, place + "with" + end,
                     place + "[" + end, place + "    Member=double" + end, place + "]" + end,
                     "game.dll : fatal error LNK1120: 1 unresolved externals" + end});
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text ==
          "scripts/Door.cpp, line 114: 'return': cannot convert with [ Member=double ]");

    // A mistake that appears inside the engine, but comes from a script.
    messages = Read({"/engine/include/engine/script.h(120,1): error C2338: static_assert failed: "
                     "'only numbers' [C:\\a.vcxproj]",
                     "/games/house/scripts/Door.cpp(31,1): note: see reference to function"});
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text ==
          "scripts/Door.cpp, line 31: static_assert failed: 'only numbers'");

    // The same from newer versions of Visual Studio, which write it as a tree.
    messages = Read({"D:\\engine\\script.h(112,19): error C2338: static assertion failed: "
                     "'only numbers' [C:\\a.vcxproj]",
                     "  (compiling source file '../../scripts/Door.cpp')",
                     "      D:\\engine\\script.h(112,19):",
                     "      the template instantiation context (the oldest one first) is",
                     "          /games/house/scripts/Door.cpp(6,1):",
                     "          see reference to function template instantiation"});
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text == "scripts/Door.cpp, line 6: static assertion failed: 'only numbers'");
    CHECK(messages[0].file == "/games/house/scripts/Door.cpp");

    // Something unknown still gives an explanation.
    messages = Read({"Killed: 9"});
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text.find("Killed: 9") != std::string::npos);
    CHECK(Read({"All is well", std::string(100000, 'x')}, false).empty());
}

TEST_CASE("a script is found although the compiler writes its path differently") {
    const Game game(NEW_PROJECT);
    // Windows can leave out the accents of "Tichý dom".
    for (const std::string line : {"C:/Games/TICHYD~1/scripts/Spin.cpp:3:1: error: oops",
                                   "/games/Tichy dom/scripts/Spin.cpp(3,1): error C1: oops"}) {
        const auto messages = ReadBuildOutput({line}, game.folder, true);
        REQUIRE(messages.size() == 1);
        CHECK(messages[0].text == "scripts/Spin.cpp, line 3: oops");
        CHECK(messages[0].file == game.folder / "scripts" / "Spin.cpp");
    }
    const auto messages =
        ReadBuildOutput({"/elsewhere/scripts/Other.cpp:3:1: error: oops"}, game.folder, true);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text == "oops");
}

TEST_CASE("other programs run in the background") {
    Process process;
    std::string error;
    CHECK_FALSE(process.Start({"there-is-no-such-program"}, error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(process.IsRunning());

    // CMake is a program that every computer with this project has.
    const auto wait = [&] {
        while (process.IsRunning()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    REQUIRE_MESSAGE(process.Start({CMAKE, "-E", "echo", "two words", "\"quotes\\", "", "ž"}, error),
                    error);
    wait();
    CHECK(process.ExitCode() == 0);
    CHECK(process.TakeLines() == std::vector<std::string>{"two words \"quotes\\  ž"});
    CHECK(process.TakeLines().empty());

    REQUIRE(process.Start({CMAKE, "-E", "cat", "no such file"}, error));
    wait();
    CHECK(process.ExitCode() != 0);

    // Stopping does not wait for the end.
    const auto start = std::chrono::steady_clock::now();
    REQUIRE(process.Start({CMAKE, "-E", "sleep", "30"}, error));
    CHECK(process.IsRunning());
    process.Stop();
    CHECK_FALSE(process.IsRunning());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
}
