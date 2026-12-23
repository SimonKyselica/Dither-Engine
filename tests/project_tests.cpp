// Builds small games with the real compiler, as the Build button does. This needs
// no graphics card, so GitHub also runs it on Windows.

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "engine/animation.h"
#include "engine/audio.h"
#include "engine/component_types.h"
#include "engine/files.h"
#include "engine/game_module.h"
#include "engine/input.h"
#include "engine/log.h"
#include "engine/model.h"
#include "engine/path_text.h"
#include "engine/physics.h"
#include "engine/prefab.h"
#include "engine/project.h"
#include "engine/scene_file.h"
#include "engine/script_runner.h"

#include "background_process.h"
#include "export_game.h"
#include "game_build.h"
#include "icon_files.h"

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#endif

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

    explicit Game(const fs::path& source,
                  const std::vector<const char*>& parts = {"CMakeLists.txt", "scripts"}) {
        fs::create_directories(folder);
        for (const char* part : parts) {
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

template <typename Result> // of a build or an export
std::string AllText(const Result& result) {
    std::string text;
    for (const BuildMessage& message : result.messages) {
        text += message.text + "\n";
    }
    return text;
}

// The models and prefabs of the sandbox, without a graphics card.
class SandboxFiles : public PrefabSource {
public:
    World* FindPrefab(AssetId id) override {
        auto& world = prefabs_[id];
        if (world) {
            return world.get();
        }
        const std::string name = AssetName(id);
        if (name.ends_with(".prefab")) {
            const auto text = ReadWholeFile(fs::path(SANDBOX) / name);
            REQUIRE_MESSAGE(text.has_value(), name);
            auto prefab = std::make_unique<World>();
            prefab->prefabs = this;
            REQUIRE(PrefabFromText(*text, *prefab).Ok());
            AssignPrefabKeys(*prefab);
            return (prefabs_[id] = std::move(prefab)).get();
        }
        ModelSettings settings;
        if (const auto text = ReadWholeFile(fs::path(SANDBOX) / (name + ".import"))) {
            CHECK(FieldsFromText(*text, ModelSettingsFields(), &settings) == "");
        }
        Model model = LoadModel(SANDBOX, name, settings);
        REQUIRE_MESSAGE(model.error.empty(), name, ": ", model.error);
        AssignPrefabKeys(*model.world);
        for (Model::Mesh& mesh : model.meshes) {
            meshes_[mesh.id] = std::move(mesh.parts);
            skeletons_[mesh.id] = model.skeleton;
        }
        return (world = std::move(model.world)).get();
    }

    const Skeleton* FindSkeleton(AssetId mesh) const {
        const auto found = skeletons_.find(mesh);
        return found != skeletons_.end() && !found->second.bones.empty() ? &found->second : nullptr;
    }

    std::vector<Vec3> Triangles(AssetId mesh) const {
        std::vector<Vec3> corners;
        if (const auto found = meshes_.find(mesh); found != meshes_.end()) {
            for (const MeshPart& part : found->second) {
                for (const auto index : part.data.indices) {
                    corners.push_back(part.data.vertices[index].position);
                }
            }
        }
        return corners;
    }

private:
    std::map<AssetId, std::unique_ptr<World>> prefabs_;
    std::map<AssetId, std::vector<MeshPart>> meshes_;
    std::map<AssetId, Skeleton> skeletons_;
};

// Plays a scene and presses keys. 50 frames are one second.
struct Playthrough {
    explicit Playthrough(const GameModule& game)
        : scripts(world, input, physics, audio, game.Scripts()) {
        world.prefabs = &files;
        input.actions = DefaultInputActions();
    }

    void Frames(int count) {
        for (int i = 0; i < count; ++i) {
            input.Update(
                [this](ControlId id) {
                    return held.contains(ControlNames()[static_cast<std::size_t>(id)]) ? 1.0f : 0.0f;
                },
                0.02f);
            scripts.Update(0.02f);
            UpdateAnimations(
                world, [this](AssetId mesh) { return files.FindSkeleton(mesh); }, 0.02f, 15.0f);
            audio.Update(0.02f);
        }
    }

    // Lets go of everything first, so that a key counts as pressed again.
    void Hold(std::set<std::string> controls, int count) {
        held.clear();
        Frames(1);
        held = std::move(controls);
        Frames(count);
    }

    SandboxFiles files;
    World world;
    Input input;
    std::set<std::string> held;
    Physics physics{world, [this](AssetId mesh) { return files.Triangles(mesh); }};
    Speakers speakers{[](AssetId file) { return ReadWholeFile(fs::path(SANDBOX) / AssetName(file)); }};
    Audio audio{world, speakers};
    ScriptRunner scripts;
};

struct LogCatcher {
    std::string text;
    LogCatcher() {
        SetLogHandler([this](LogLevel, const std::string& line) { text += line + "\n"; });
    }
    ~LogCatcher() { SetLogHandler(nullptr); }
};

// Runs a program until it ends. Returns its exit code and everything it wrote.
std::pair<int, std::string> Run(const std::vector<std::string>& command) {
    Process process;
    std::string text;
    REQUIRE_MESSAGE(process.Start(command, text), text);
    while (process.IsRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (const std::string& line : process.TakeLines()) {
        text += line + "\n";
    }
    return {process.ExitCode(), text};
}

ExportResult Export(const ExportOrder& order) {
    GameExport exporting;
    std::string error;
    REQUIRE_MESSAGE(exporting.Start(order, error), error);
    for (;;) {
        if (auto result = exporting.Update()) {
            CHECK_FALSE(exporting.IsRunning());
            return *result;
        }
        // GitHub's computers need some minutes for the physics library.
        REQUIRE(exporting.Seconds() < 900.0f);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

fs::path ProgramIn(const fs::path& game) {
#if defined(__APPLE__)
    return game / "Contents" / "MacOS" / "game";
#else
    return game / (game.filename() += ".exe");
#endif
}

fs::path PackIn(const fs::path& game) {
#if defined(__APPLE__)
    return game / "Contents" / "Resources" / "game.data";
#else
    return game / "game.data";
#endif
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
        Physics physics(world);
        Speakers speakers([](AssetId) { return std::nullopt; });
        Audio audio(world, speakers);
        ScriptRunner scripts(world, input, physics, audio, module.Scripts());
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
        Physics physics(world);
        Speakers speakers([](AssetId) { return std::nullopt; });
        Audio audio(world, speakers);
        ScriptRunner scripts(world, input, physics, audio, module.Scripts());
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

TEST_CASE("you walk around a Blender room, open a door and shoot a target") {
    const Game game(SANDBOX);
    const BuildResult result = game.Build();
    REQUIRE_MESSAGE(result.succeeded, game.Log());
    CHECK_MESSAGE(result.messages.empty(), AllText(result));
    GameModule module;
    std::string error;
    REQUIRE_MESSAGE(module.Load(GameLibraryOf(game.folder), error), error);
    const LogCatcher log;

    SUBCASE("in the scene of the sandbox") {
        // You will change this scene, so this only looks whether it runs.
        Playthrough play(module);
        REQUIRE(LoadScene(fs::path(SANDBOX) / "scenes" / "test_room.scene", play.world).Ok());
        for (auto [entity, scripts] : play.world.View<Scripts>().each()) {
            for (const ScriptSlot& slot : scripts.list) {
                CHECK_MESSAGE(module.FindScript(slot.type), slot.type);
            }
        }
        play.Frames(100);
        CHECK(play.input.IsMouseLocked());
    }

    SUBCASE("in a level with the same models") {
        Playthrough play(module);
        World& world = play.world;
        AddPrefab(world, Asset("models/hall.glb"));
        const Entity door = AddPrefab(world, Asset("models/door.glb"));
        world.Get<Transform>(door).position = {-1.5f, 0, -6};
        world.Add<Scripts>(door).list = {{"Door", {{"openAngle", "95.0"}}}};
        const Entity balcony = AddPrefab(world, Asset("models/balcony.glb"));
        world.Get<Transform>(balcony).position = {5.1f, 0, -0.75f};
        const Entity corridor = AddPrefab(world, Asset("models/corridor.glb"));
        world.Get<Transform>(corridor).position = {0, 0, -9};
        const Entity target = AddPrefab(world, Asset("models/target.glb"));
        world.Get<Transform>(target).position = {-0.75f, 0, -11};
        world.Add<Scripts>(target).list = {{"Target", {}}};
        const Entity lamp = world.CreateEntity("Lamp");
        world.Add(lamp, Light{.intensity = 2.0f});
        const Entity sensor = world.CreateEntity("Sensor");
        world.Get<Transform>(sensor).position = {0, 1.5f, -8};
        world.Add(sensor, Collider{.shape = Collider::Shape::Box, .size = {3, 3, 2}, .trigger = true});
        world.Add<Scripts>(sensor).list = {{"MotionSensor", {{"lamp", "\"Lamp\""}}}};

        const Entity player = world.CreateEntity("Player");
        world.Add<CharacterController>(player);
        world.Add<Scripts>(player).list = {{"Player", {}}};
        const Entity eyes = world.CreateEntity("Eyes", player);
        world.Get<Transform>(eyes).position.y = 1.65f;
        world.Add<Camera>(eyes);
        world.Add<Scripts>(eyes).list = {{"Gun", {}}};
        const auto place = [&]() -> Transform& { return world.Get<Transform>(player); };
        const auto start = [&](Vec3 position, float turn) {
            place() = {.position = position, .rotation = {0, turn, 0}};
            play.Hold({}, 5);
        };

        // Walls stop you, and you slide along them.
        start({0, 0, 4}, 180.0f);
        CHECK(place().position.y == doctest::Approx(0.0f).epsilon(0.05));
        play.Hold({"W"}, 100);
        CHECK(place().position.z == doctest::Approx(5.7f).epsilon(0.01));
        play.Hold({"W", "D"}, 50); // to the right, which is -X now
        CHECK(place().position.x < -1.0f);

        // Up the stairs, which have five steps.
        start({5.1f, 0, 3.2f}, 0.0f);
        play.Hold({"W"}, 75);
        CHECK(place().position.y == doctest::Approx(1.5f).epsilon(0.05));
        CHECK(place().position.z == doctest::Approx(-0.55f).epsilon(0.1));

        // Below the balcony there is only room to crouch, and none to stand up.
        start({3.4f, 0, -0.75f}, -90.0f);
        play.Hold({"W"}, 50);
        CHECK(place().position.x < 4.0f);
        play.Hold({"W", "Left control"}, 80);
        CHECK(place().position.x > 4.6f);
        CHECK(world.WorldMatrix(eyes).origin.y < 1.0f);
        play.Hold({}, 50);
        CHECK(world.Get<CharacterController>(player).crouching);
        play.Hold({"S"}, 120);
        CHECK_FALSE(world.Get<CharacterController>(player).crouching);
        CHECK(world.WorldMatrix(eyes).origin.y == doctest::Approx(1.65f).epsilon(0.02));

        // A jump.
        play.Hold({"Space"}, 15);
        CHECK(place().position.y > 0.5f);
        play.Hold({}, 60);
        CHECK(place().position.y == doctest::Approx(0.0f).epsilon(0.05));

        // The door is in the way until it is opened. You must look at it.
        start({-0.75f, 0, -4.5f}, 180.0f);
        play.Hold({"E"}, 60);
        CHECK(world.Get<Transform>(door).rotation.y == 0.0f);
        start({-0.75f, 0, -4.5f}, 0.0f);
        play.Hold({"W"}, 60);
        CHECK(place().position.z > -5.7f);
        play.Hold({"E"}, 60);
        CHECK(world.Get<Transform>(door).rotation.y == 95.0f);

        // The lamp goes on when you walk through.
        CHECK(world.Get<Light>(lamp).intensity == 0.0f);
        play.Hold({"W"}, 60);
        CHECK(place().position.z < -7.0f);
        CHECK(world.Get<Light>(lamp).intensity == 2.0f);

        // The target falls when it is hit, and stands up again.
        const auto lean = [&] { return world.Get<Transform>(target).rotation.x; };
        CHECK(lean() == 0.0f);
        play.Hold({"Left mouse button"}, 30);
        CHECK(lean() == doctest::Approx(-85.0f));
        play.Hold({}, 220);
        CHECK(lean() == 0.0f);
        place().rotation.y = 90.0f; // away from it
        play.Hold({"Left mouse button"}, 30);
        CHECK(lean() == 0.0f);

        const float before = place().rotation.y;
        play.Hold({"Mouse X"}, 10); // to the right
        CHECK(place().rotation.y < before);
    }

    SUBCASE("while an enemy walks from left to right") {
        Playthrough play(module);
        World& world = play.world;
        AddPrefab(world, Asset("models/hall.glb"));
        const Entity path = world.CreateEntity("Path");
        for (const float x : {3.0f, -3.0f}) {
            world.Get<Transform>(world.CreateEntity("Place", path)).position = {x, 0, -4};
        }
        const Entity enemy = AddPrefab(world, Asset("models/enemy.glb"));
        world.Get<Transform>(enemy) = {.position = {-3, 0, -4}, .rotation = {0, 90, 0}};
        world.Add<CharacterController>(enemy);
        world.Add<Scripts>(enemy).list = {{"Enemy", {{"path", "\"Path\""}}}};
        const Entity player = world.CreateEntity("Player");
        world.Get<Transform>(player).position = {0, 1.65f, 0};
        world.Add<Camera>(player);
        world.Add<Scripts>(player).list = {{"Gun", {}}};
        const auto animator = [&]() -> Animator& { return world.Get<Animator>(enemy); };
        const auto x = [&] { return world.Get<Transform>(enemy).position.x; };

        // Listen for the beginning of every step. Between two of them, it is silent.
        struct Step {
            float left, right, x;
        };
        std::vector<Step> steps;
        bool silent = true;
        play.Frames(1); // it starts to walk
        for (int i = 0; i < 1000 && animator().animation != "Idle"; ++i) {
            play.Frames(1);
            std::vector<float> samples(400);
            play.speakers.Mix(samples.data(), 200);
            Step step{0.0f, 0.0f, x()};
            for (std::size_t n = 0; n < samples.size(); n += 2) {
                step.left += std::abs(samples[n]);
                step.right += std::abs(samples[n + 1]);
            }
            if (silent && step.left > 0.0f) {
                steps.push_back(step);
            }
            silent = step.left == 0.0f;
            CHECK(std::abs(world.Get<Transform>(enemy).position.z + 4.0f) < 0.3f);
        }
        CHECK(x() > 2.7f);
        // 6 units with 1.14 units for every two steps.
        CHECK(steps.size() >= 9);
        CHECK(steps.size() <= 13);
        REQUIRE(steps.size() > 2);
        CHECK(steps.front().left > steps.front().right * 1.5f);
        CHECK(steps.back().right > steps.back().left * 1.5f);

        // It turns around and comes back.
        play.Frames(250);
        CHECK(animator().animation == "Walk");
        CHECK(x() < 2.0f);
        CHECK(world.WorldMatrix(enemy).Forward().x < -0.99f);

        // Three shots, and it falls over. After a while it goes on.
        for (int shot = 0; shot < 3; ++shot) {
            CHECK(animator().animation == "Walk");
            const Vec3 way = world.Get<Transform>(enemy).position;
            world.Get<Transform>(player).rotation = {
                -5, std::atan2(-way.x, -way.z) / kDegreesToRadians, 0};
            play.Hold({"Left mouse button"}, 1);
            play.Hold({}, 11);
        }
        CHECK(animator().animation == "Fall");
        play.Frames(100);
        CHECK(animator().finished);
        const float where = x();
        play.Frames(120);
        CHECK(x() == where);
        CHECK(animator().animation == "Idle");
        play.Frames(150);
        CHECK(animator().animation == "Walk");
        CHECK(x() < where - 0.3f);
    }
    CHECK_MESSAGE(log.text.empty(), log.text); // no script was stopped
    module.Unload();
}

TEST_CASE("the sandbox becomes a game that needs no editor") {
    const std::vector<const char*> folders = {"scripts",   "scenes",  "models",
                                              "materials", "prefabs", "textures"};
    std::vector<const char*> parts = folders;
    parts.push_back("CMakeLists.txt");
    const Game game(SANDBOX, parts);
    game.Write("notes.txt", "secret");
    std::string error;
    std::vector<std::string> warnings;
    ExportOrder order{game.folder, {}, game.root / "games"};
    REQUIRE(ProjectFromText(*ReadWholeFile(fs::path(SANDBOX) / kProjectFile), order.settings,
                            error, warnings));
    order.settings.name = "Tichý dom & Žaba";
    order.settings.window.icon = Asset("textures/wood.png");

    // Only what a game needs goes into the pack.
    std::set<std::string> names;
    for (const PackedFile& file : AssetsOf(game.folder)) {
        names.insert(file.name);
    }
    CHECK(names.contains("scenes/test_room.scene"));
    CHECK(names.contains("models/hall.glb"));
    CHECK(names.contains("textures/brick.png"));
    CHECK_FALSE(names.contains("models/hall.blend"));
    CHECK_FALSE(names.contains("scripts/Door.cpp"));
    CHECK_FALSE(names.contains("scripts/notes.txt"));

    ExportResult result = Export(order);
    const auto log = [&] {
        return ReadWholeFile(BuildFolder(game.folder, BuildKind::Exported) / "last-build.txt")
            .value_or("(no log)");
    };
    REQUIRE_MESSAGE(result.succeeded, AllText(result), log());
    CHECK_MESSAGE(result.messages.empty(), AllText(result));
    CHECK(result.game == ExportedGame(order.folder, order.settings.name));

    // It works although the project is gone, as on the computer of a friend. Its build
    // folder stays, because helpers of Visual Studio can still be busy in there.
    const fs::path hidden = game.root / "hidden";
    const auto move = [&folders](const fs::path& from, const fs::path& to) {
        fs::create_directories(to);
        for (const char* folder : folders) {
            fs::rename(from / folder, to / folder);
        }
    };
    move(game.folder, hidden);
    const std::string program = PathText(ProgramIn(result.game));
    auto [code, text] = Run({program, "--check"});
    CHECK_MESSAGE(code == 0, text);
    CHECK_MESSAGE(text.find("8 scripts, starts with scenes/test_room.scene") != std::string::npos,
                  text);
    move(hidden, game.folder);

    // Nobody learns from it who made it, or on which computer.
    const std::string contents = *ReadWholeFile(ProgramIn(result.game));
    CHECK(contents.size() > 1000000);
    CHECK(contents.find(PathText(game.root.filename())) == std::string::npos);
    CHECK(contents.find(PathText(fs::path(SANDBOX).parent_path().parent_path())) ==
          std::string::npos);

#if defined(__APPLE__)
    CHECK(Run({"/usr/bin/codesign", "--verify", "--strict", PathText(result.game)}).first == 0);
    CHECK(Run({"/usr/bin/plutil", "-lint", PathText(result.game / "Contents" / "Info.plist")})
              .first == 0);
    CHECK(fs::exists(result.game / "Contents" / "Resources" / "icon.icns"));
    CHECK(fs::exists(result.game / "Contents" / "Resources" / "licenses.txt"));
#elif defined(_WIN32)
    CHECK(fs::exists(result.game / "licenses.txt"));
    const HMODULE library = LoadLibraryExW(ProgramIn(result.game).c_str(), nullptr,
                                          LOAD_LIBRARY_AS_DATAFILE);
    REQUIRE(library != nullptr);
    const wchar_t* icons = MAKEINTRESOURCEW(14); // RT_GROUP_ICON is not for the W functions
    CHECK(FindResourceW(library, L"GLFW_ICON", icons) != nullptr);
    FreeLibrary(library);
#endif

    // The second time is quick, and brings the changes.
    REQUIRE(WriteWholeFile(game.folder / "scenes" / "second.scene",
                           *ReadWholeFile(game.folder / "scenes" / "test_room.scene"), error));
    order.settings.startScene = "scenes/second.scene";
    order.settings.window.icon = AssetId::None;
    result = Export(order);
    REQUIRE_MESSAGE(result.succeeded, AllText(result), log());
    std::tie(code, text) = Run({program, "--check"});
    CHECK_MESSAGE(code == 0, text);
    CHECK_MESSAGE(text.find("starts with scenes/second.scene") != std::string::npos, text);

    // What is missing or damaged is explained.
    const std::string pack = *ReadWholeFile(PackIn(result.game));
    REQUIRE(WriteWholeFile(PackIn(result.game), pack.substr(0, 100), error));
    std::tie(code, text) = Run({program, "--check"});
    CHECK(code == 1);
    CHECK_MESSAGE(text.find("game.data is damaged") != std::string::npos, text);
    fs::remove(PackIn(result.game));
    std::tie(code, text) = Run({program, "--check"});
    CHECK(code == 1);
    CHECK_MESSAGE(text.find("game.data is missing") != std::string::npos, text);

    // Without the pack, this could be anything. So it is not replaced.
    GameExport exporting;
    CHECK(IsInTheWay(result.game));
    CHECK_FALSE(exporting.Start(order, error));
    CHECK(fs::exists(ProgramIn(result.game)));

    // A mistake in the code is explained as usual, and leaves no half game behind.
    game.Write("Broken.cpp", "int Twice(int number) { return nmuber * 2; }\n");
    order.folder = game.root / "other";
    result = Export(order);
    CHECK_FALSE(result.succeeded);
    CHECK_MESSAGE(AllText(result).find("scripts/Broken.cpp, line 1:") != std::string::npos,
                  AllText(result), log());
    CHECK_FALSE(fs::exists(order.folder));
}

TEST_CASE("a picture becomes an icon in all sizes") {
    ImageData picture(40, 20); // not square
    for (std::size_t i = 0; i < picture.pixels.size(); i += 4) {
        picture.pixels[i] = 200;
        picture.pixels[i + 3] = 255;
    }
    const auto byte = [](const std::string& text, std::size_t at) {
        return static_cast<std::size_t>(static_cast<unsigned char>(text[at]));
    };
    const auto check = [](const std::string& png, int size) {
        std::string error;
        const auto image = DecodeImage(png, error);
        REQUIRE_MESSAGE(image.has_value(), error);
        CHECK(image->width == size);
        CHECK(image->height == size);
        CHECK(image->At(size / 2, size / 2)[0] == 200);
        CHECK(image->At(size / 2, size / 2)[3] == 255);
        CHECK(image->At(size / 2, 0)[3] == 0); // see-through above and below
    };

    const std::string mac = MacIcon(picture);
    CHECK(mac.starts_with("icns"));
    std::vector<int> sizes = {16, 32, 32, 64, 128, 256, 256, 512, 512, 1024};
    std::size_t at = 8;
    for (const int size : sizes) {
        REQUIRE(at + 8 < mac.size());
        const std::size_t length = byte(mac, at + 4) << 24 | byte(mac, at + 5) << 16 |
                                   byte(mac, at + 6) << 8 | byte(mac, at + 7);
        check(mac.substr(at + 8, length - 8), size);
        at += length;
    }
    CHECK(at == mac.size());

    const std::string windows = WindowsIcon(picture);
    sizes = {16, 24, 32, 48, 64, 256};
    CHECK(byte(windows, 4) == sizes.size());
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        const std::size_t entry = 6 + 16 * i;
        const auto number = [&](std::size_t place) {
            return byte(windows, place) | byte(windows, place + 1) << 8 |
                   byte(windows, place + 2) << 16 | byte(windows, place + 3) << 24;
        };
        CHECK(byte(windows, entry) == static_cast<std::size_t>(sizes[i] % 256));
        check(windows.substr(number(entry + 12), number(entry + 8)), sizes[i]);
    }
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
