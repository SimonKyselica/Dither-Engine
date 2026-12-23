// Loads project files the way the editor does, and changes them on disk. This
// needs a graphics card.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "engine/animation.h"
#include "engine/asset_library.h"
#include "engine/component_types.h"
#include "engine/files.h"
#include "engine/log.h"
#include "engine/scene_file.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

const fs::path kAssets = TEST_ASSETS;

struct Project {
    fs::path folder =
        fs::temp_directory_path() / ("dither-library-" + std::to_string(std::random_device{}()));
    Renderer renderer;
    AssetLibrary library{renderer};
    World world;
    Picture picture;
    int errors = 0;
    int saves = 0;

    Project() {
        fs::create_directories(folder);
        Copy("room.glb", "models/room.glb");
        library.Open(folder);
        world.prefabs = &library;
        SetLogHandler([this](LogLevel level, const std::string&) {
            errors += level != LogLevel::Info;
        });
    }
    ~Project() {
        SetLogHandler(nullptr);
        fs::remove_all(folder);
    }

    // Files must get a new time, even when tests are faster than the clock of the
    // file system.
    void Touch(const fs::path& file) {
        fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::seconds(++saves));
    }
    void Copy(const char* from, const char* to) {
        fs::create_directories((folder / to).parent_path());
        fs::copy_file(kAssets / from, folder / to, fs::copy_options::overwrite_existing);
        Touch(folder / to);
    }
    void Write(const char* name, const std::string& text) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
        Touch(folder / name);
    }
    void Draw() {
        renderer.Render(world, {}, {}, 320, 240, picture);
    }
    // Returns true if something was reloaded.
    bool Update() {
        const bool first = library.FindChanges();
        CHECK_FALSE(first); // a new version must stay the same for two looks
        if (!library.FindChanges()) {
            return false;
        }
        const std::string text = SceneToText(world);
        library.Reload();
        CHECK(SceneFromText(text, world).Ok());
        return true;
    }
};

} // namespace

TEST_CASE("a new export from Blender updates the scene") {
    Project project;
    World& world = project.world;
    const Entity room = AddPrefab(world, Asset("models/room.glb"));
    REQUIRE(room != kNoEntity);
    CHECK(project.renderer.HasMesh(Asset("models/room.glb#Wall mesh")));
    CHECK(project.renderer.HasTexture(Asset("models/room.glb#checker")));
    world.Get<Transform>(world.Find("Wall")).position = {0, 5, 0};
    CHECK_FALSE(project.Update());

    // The new file has only one object.
    project.Copy("one.glb", "models/room.glb");
    CHECK(project.Update());
    CHECK(world.Children(world.Roots()[0]).empty());
    CHECK_FALSE(project.renderer.HasMesh(Asset("models/room.glb#Wall mesh")));
    CHECK(project.renderer.HasMesh(Asset("models/room.glb#Handle mesh")));
    CHECK_FALSE(project.Update()); // nothing more to do

    // A broken file changes nothing, and is reported once.
    const int errors = project.errors;
    project.Write("models/room.glb", "half a file");
    CHECK(project.Update());
    CHECK(project.errors == errors + 1);
    CHECK(project.renderer.HasMesh(Asset("models/room.glb#Handle mesh")));
    CHECK_FALSE(project.Update());

    // The first version comes back, and with it the changes from the scene.
    project.Copy("room.glb", "models/room.glb");
    CHECK(project.Update());
    CHECK(world.Get<Transform>(world.Find("Wall")).position == Vec3{0, 5, 0});

    fs::remove(project.folder / "models/room.glb");
    CHECK(project.Update());
    CHECK(world.Find("Wall") == kNoEntity);
    CHECK_FALSE(project.renderer.HasMesh(Asset("models/room.glb#Wall mesh")));
    project.Copy("room.glb", "models/room.glb");
    CHECK(project.Update());
    CHECK(world.Get<Transform>(world.Find("Wall")).position == Vec3{0, 5, 0});
}

TEST_CASE("a new export can have other bones and animations") {
    Project project;
    World& world = project.world;
    const auto update = [&](float dt) {
        UpdateAnimations(
            world, [&](AssetId mesh) { return project.library.FindSkeleton(mesh); }, dt);
    };
    project.Copy("crane.glb", "models/thing.glb");
    const Entity thing = AddPrefab(world, Asset("models/thing.glb"));
    REQUIRE(thing != kNoEntity);
    CHECK(project.library.InfoAbout(Asset("models/thing.glb"))->animations.size() == 2);
    update(0.1f);
    const std::size_t joints = world.Get<Animator>(thing).state.joints.size();
    CHECK(joints > 0);
    project.Draw();

    // This one is all different. The entity in the scene has another number afterwards.
    project.Copy("gate.glb", "models/thing.glb");
    CHECK(project.Update());
    project.Draw(); // before the bones have been updated
    update(0.1f);
    project.Draw();
    CHECK(project.library.InfoAbout(Asset("models/thing.glb"))->animations.size() == 1);

    project.Copy("one.glb", "models/thing.glb"); // nothing moves any more
    CHECK(project.Update());
    update(0.1f);
    project.Draw();
    CHECK(project.library.FindSkeleton(Asset("models/thing.glb#Handle mesh")) == nullptr);
}

TEST_CASE("sounds are read from the project and noticed when they change") {
    Project project;
    const AssetId step = Asset("sounds/step.wav");
    CHECK_FALSE(project.library.ReadSound(step));
    project.Write("sounds/step.wav", "one");
    CHECK(project.library.ReadSound(step) == "one");
    project.library.FindChanges();
    project.library.FindChanges();
    project.library.Reload();
    project.Write("sounds/step.wav", "two!");
    project.library.FindChanges();
    REQUIRE(project.library.FindChanges());
    const std::vector<AssetId> changed = project.library.Reload();
    CHECK(std::find(changed.begin(), changed.end(), step) != changed.end());
    CHECK(project.library.ReadSound(step) == "two!");
    const auto& sounds = project.library.Files(FileKind::Sound);
    CHECK(std::vector<AssetId>(sounds.begin(), sounds.end()) == std::vector{step});
}

TEST_CASE("a file that is still being written is left alone") {
    Project project;
    AddPrefab(project.world, Asset("models/room.glb"));
    project.Copy("one.glb", "models/room.glb");
    CHECK_FALSE(project.library.FindChanges());
    project.Copy("room.glb", "models/room.glb"); // changed again before the second look
    CHECK_FALSE(project.library.FindChanges());
    CHECK(project.library.FindChanges());
}

TEST_CASE("pictures and materials load when something shows them") {
    Project project;
    World& world = project.world;
    project.Copy("checker.png", "textures/checker.png");
    project.Write("materials/floor.material",
                  R"({"texture": "textures/checker.png", "tint": [1, 0, 0], "blend": "Solid"})");
    const AssetId floor = Asset("materials/floor.material");
    const AssetId checker = Asset("textures/checker.png");
    project.library.FindChanges();
    CHECK(project.library.Files(FileKind::Material) == std::vector{floor});
    CHECK(project.library.Files(FileKind::Picture) == std::vector{checker});
    CHECK_FALSE(project.renderer.HasTexture(checker)); // nobody needs it yet

    const Entity room = AddPrefab(world, Asset("models/room.glb"));
    world.Get<MeshRenderer>(world.Children(room)[0]).material = floor;
    project.Draw();
    REQUIRE(project.renderer.FindMaterial(floor));
    CHECK(project.renderer.FindMaterial(floor)->tint == Vec3{1, 0, 0});
    CHECK(project.renderer.FindMaterial(floor)->blend == Material::Blend::Solid);
    CHECK(project.renderer.HasTexture(checker));
    CHECK(project.errors == 0);

    project.Write("materials/floor.material", R"({"tint": [0, 1, 0]})");
    CHECK(project.Update());
    CHECK(project.renderer.FindMaterial(floor)->tint == Vec3{0, 1, 0});

    // Something that does not exist yet appears as soon as it does.
    world.Get<MeshRenderer>(world.Find("Door")).material = Asset("textures/new.png");
    project.Draw();
    CHECK_FALSE(project.renderer.HasTexture(Asset("textures/new.png")));
    project.Copy("fence.png", "textures/new.png");
    CHECK(project.Update());
    CHECK(project.renderer.HasTexture(Asset("textures/new.png")));
    CHECK(project.errors == 0);
}

TEST_CASE("other files that belong to a model count too") {
    Project project;
    for (const char* name : {"room.obj", "room.mtl", "checker.png", "fence.png"}) {
        project.Copy(name, (std::string("models/obj/") + name).c_str());
    }
    const AssetId model = Asset("models/obj/room.obj");
    AddPrefab(project.world, model);
    CHECK(project.renderer.FindMaterial(Asset("models/obj/room.obj#Paint"))->tint.x < 0.8f);
    project.Write("models/obj/room.mtl", "newmtl Paint\nKd 1 1 1\n");
    CHECK(project.Update());
    CHECK(project.renderer.FindMaterial(Asset("models/obj/room.obj#Paint"))->tint.x == 1.0f);

    REQUIRE(project.library.InfoAbout(model));
    const int triangles = project.library.InfoAbout(model)->triangles;
    CHECK(project.library.SettingsFileOf(model) == project.folder / "models/obj/room.obj.import");
    project.Write("models/obj/room.obj.import", R"({"scale": 2, "longestEdge": 0})");
    CHECK(project.Update());
    CHECK(project.library.InfoAbout(model)->settings.scale == 2.0f);
    CHECK(project.library.InfoAbout(model)->triangles < triangles);
}

TEST_CASE("prefabs follow the models inside them, and cannot contain themselves") {
    Project project;
    World& world = project.world;
    const Entity room = AddPrefab(world, Asset("models/room.glb"));
    const Entity house = world.CreateEntity("House");
    REQUIRE(world.SetParent(room, house));
    project.Write("prefabs/house.prefab", PrefabToText(world, house));
    world.Clear();
    REQUIRE(AddPrefab(world, Asset("prefabs/house.prefab")) != kNoEntity);
    CHECK(world.Find("Wall") != kNoEntity);
    project.Copy("one.glb", "models/room.glb");
    CHECK(project.Update());
    CHECK(world.Find("House") != kNoEntity);
    CHECK(world.Find("Wall") == kNoEntity);
    CHECK(world.Children(world.Roots()[0]).size() == 1);

    project.Write("prefabs/a.prefab", R"({"format": 1, "prefab": {"name": "A", "children": [
        {"name": "B", "prefab": "prefabs/b.prefab"}]}})");
    project.Write("prefabs/b.prefab", R"({"format": 1, "prefab": {"name": "B", "children": [
        {"name": "A", "prefab": "prefabs/a.prefab"}]}})");
    CHECK(AddPrefab(world, Asset("prefabs/a.prefab")) != kNoEntity);
    CHECK(project.errors > 0);
    SceneToText(world);
}

TEST_CASE("names and paths belong together") {
    Project project;
    const AssetLibrary& library = project.library;
    const AssetId room = Asset("models/room.glb");
    CHECK(library.PathOf(room) == project.folder / "models/room.glb");
    CHECK(library.NameOf(project.folder / "models" / "room.glb") == room);
    CHECK(library.NameOf(project.folder / "models" / ".." / "models" / "room.glb") == room);
    CHECK(library.NameOf(project.folder.parent_path() / "room.glb") == AssetId::None);
    CHECK(library.NameOf(project.folder) == AssetId::None);
    CHECK(KindOfFile("A/B.PNG") == FileKind::Picture);
    CHECK(KindOfFile("sandbox_game.cpp") == FileKind::Other);
}
