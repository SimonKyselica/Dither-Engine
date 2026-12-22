#include <doctest/doctest.h>

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "engine/prefab.h"
#include "engine/scene_file.h"

using namespace engine;

namespace {

// Prefabs that exist only in memory.
class Shelf : public PrefabSource {
public:
    World* FindPrefab(AssetId id) override {
        const auto found = prefabs_.find(id);
        return found != prefabs_.end() ? found->second.get() : nullptr;
    }

    World& Make(const std::string& name) {
        auto& world = prefabs_[Asset(name)] = std::make_unique<World>();
        world->prefabs = this;
        return *world;
    }

    void Read(const std::string& name, const std::string& text) {
        auto world = std::make_unique<World>();
        world->prefabs = this;
        const SceneLoadResult result = PrefabFromText(text, *world);
        REQUIRE_MESSAGE(result.Ok(), result.error);
        AssignPrefabKeys(*world);
        prefabs_[Asset(name)] = std::move(world);
    }

    void Remove(const std::string& name) { prefabs_.erase(Asset(name)); }

private:
    std::map<AssetId, std::unique_ptr<World>> prefabs_;
};

// A room with a door that has a handle, and two crates with the same name. This
// is what a model from Blender turns into.
void MakeRoom(Shelf& shelf, bool newVersion = false) {
    World& room = shelf.Make("models/room.glb");
    const Entity top = room.CreateEntity("room");
    if (newVersion) {
        const Entity window = room.CreateEntity("Window", top);
        room.Add(window, MeshRenderer{.mesh = Asset("models/room.glb#Window")});
    }
    const Entity door = room.CreateEntity("Door", top);
    room.Add(door, MeshRenderer{.mesh = Asset("models/room.glb#Door")});
    room.Get<Transform>(door).position = {newVersion ? 3.0f : 2.0f, 0, 0};
    room.Get<Transform>(door).scale = {1, newVersion ? 2.0f : 1.0f, 1};
    if (!newVersion) {
        room.CreateEntity("Handle", door);
    }
    room.CreateEntity("Crate", top);
    room.CreateEntity("Crate", top);
    AssignPrefabKeys(room);
}

struct Setup {
    Shelf shelf;
    World world;
    Setup() {
        world.prefabs = &shelf;
        MakeRoom(shelf);
    }
    // Saves and loads the scene, and checks that nothing changes on the way.
    void RoundTrip() {
        const std::string text = SceneToText(world);
        const SceneLoadResult result = SceneFromText(text, world);
        REQUIRE_MESSAGE(result.Ok(), result.error);
        CHECK(result.warnings.empty());
        CHECK(SceneToText(world) == text);
    }
    // What the editor does when a file has changed.
    template <typename Change>
    SceneLoadResult Update(Change change) {
        const std::string text = SceneToText(world);
        change();
        return SceneFromText(text, world);
    }
};

} // namespace

TEST_CASE("a copy of a prefab is only a link in the scene file") {
    Setup s;
    const Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    REQUIRE(room != kNoEntity);
    s.world.Get<Transform>(room).position = {0, 0, 7};
    CHECK(s.world.WorldMatrix(s.world.Find("Door")).origin == Vec3{2, 0, 7});

    const std::string text = SceneToText(s.world);
    CHECK(text.find("models/room.glb\"") != std::string::npos);
    CHECK(text.find("Door") == std::string::npos);
    s.RoundTrip();
    CHECK(s.world.Find("Handle") != kNoEntity);
    CHECK(AddPrefab(s.world, Asset("models/other.glb")) == kNoEntity);
}

TEST_CASE("changes to a copy survive a new version of the model") {
    Setup s;
    const Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    AddPrefab(s.world, Asset("models/room.glb")); // a second one without changes
    const Entity door = s.world.Children(room)[0];
    const Entity crate = s.world.Children(room)[1];
    const Entity secondCrate = s.world.Children(room)[2];
    s.world.Get<MeshRenderer>(door).tint = {1, 0, 0};
    s.world.Get<Transform>(door).rotation = {0, 45, 0};
    s.world.Add(door, Light{.intensity = 3.0f});           // an added component
    s.world.Get<Name>(s.world.Children(door)[0]).value = "Knob"; // a new name
    const Entity sign = s.world.CreateEntity("Sign", door);      // an added object
    s.world.Get<Transform>(sign).position = {0, 1, 0};
    s.world.DestroyEntity(crate);
    s.world.Get<Transform>(secondCrate).position = {9, 9, 9};
    s.RoundTrip();

    const SceneLoadResult result = s.Update([&] { MakeRoom(s.shelf, true); });
    CHECK(result.warnings.empty());

    const Entity changed = s.world.Roots()[0];
    const Entity plain = s.world.Roots()[1];
    // The new object is there, in both copies.
    CHECK(s.world.Get<Name>(s.world.Children(changed)[0]).value == "Window");
    CHECK(s.world.Get<Name>(s.world.Children(plain)[0]).value == "Window");
    REQUIRE(s.world.Children(changed).size() == 3); // window, door, one crate
    CHECK(s.world.Children(plain).size() == 4);

    const Entity newDoor = s.world.Children(changed)[1];
    const Transform& transform = s.world.Get<Transform>(newDoor);
    CHECK(transform.position == Vec3{3, 0, 0});   // from the new model
    CHECK(transform.scale == Vec3{1, 2, 1});      // from the new model
    CHECK(transform.rotation == Vec3{0, 45, 0});  // from the scene
    CHECK(s.world.Get<MeshRenderer>(newDoor).tint == Vec3{1, 0, 0});
    CHECK(s.world.Get<Light>(newDoor).intensity == 3.0f);
    CHECK(s.world.Get<Name>(s.world.Children(newDoor)[0]).value == "Sign");
    CHECK(s.world.Get<Transform>(s.world.Children(changed)[2]).position == Vec3{9, 9, 9});
    CHECK(s.world.Get<MeshRenderer>(s.world.Children(plain)[1]).tint == Vec3{1, 1, 1});

    // The handle is gone, but its new name is not forgotten.
    REQUIRE(result.notes.size() == 1);
    CHECK(result.notes[0].find("Handle") != std::string::npos);
    s.RoundTrip();
    s.Update([&] { MakeRoom(s.shelf); });
    CHECK(s.world.Find("Knob") != kNoEntity);
    CHECK(s.world.Find("Window") == kNoEntity);
}

TEST_CASE("a missing file loses nothing") {
    Setup s;
    const Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    s.world.Get<Transform>(room).position = {1, 2, 3};
    s.world.Get<Name>(room).value = "My room";
    s.world.Add(room, Light{.range = 5.0f});
    s.world.Get<MeshRenderer>(s.world.Children(room)[0]).tint = {0, 1, 0};
    s.world.CreateEntity("Extra", room);
    const std::string before = SceneToText(s.world);

    const SceneLoadResult result = s.Update([&] { s.shelf.Remove("models/room.glb"); });
    CHECK(result.warnings.empty());
    CHECK(result.notes.size() == 1);
    const Entity empty = s.world.Find("My room");
    REQUIRE(empty != kNoEntity);
    CHECK(s.world.Children(empty).size() == 1);
    CHECK(s.world.Get<Transform>(empty).position == Vec3{1, 2, 3});
    s.RoundTrip();
    s.world.Get<Transform>(s.world.Find("My room")).position = {4, 4, 4}; // can still be moved

    s.Update([&] { MakeRoom(s.shelf); });
    s.world.Get<Transform>(s.world.Find("My room")).position = {1, 2, 3};
    CHECK(SceneToText(s.world) == before);
}

TEST_CASE("every entity knows its original") {
    Setup s;
    const Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    const Entity door = s.world.Children(room)[0];
    const Entity handle = s.world.Children(door)[0];
    const auto original = FindOriginal(s.world, handle);
    REQUIRE(original.has_value());
    CHECK(original->prefab->Get<Name>(original->entity).value == "Handle");
    CHECK(original->copy == room);
    CHECK(FindOriginal(s.world, room).has_value());

    const Entity added = s.world.CreateEntity("Door", room);
    CHECK_FALSE(FindOriginal(s.world, added).has_value());
    const Entity twin = s.world.DuplicateEntity(door);
    CHECK_FALSE(FindOriginal(s.world, twin).has_value());
    CHECK_FALSE(FindOriginal(s.world, s.world.Children(twin)[0]).has_value());
    CHECK(FindOriginal(s.world, door).has_value());
    CHECK_FALSE(FindOriginal(s.world, kNoEntity).has_value());

    // Taken out of the room, it is an object like any other.
    REQUIRE(s.world.SetParent(door, kNoEntity));
    CHECK_FALSE(FindOriginal(s.world, handle).has_value());
    s.RoundTrip();
    CHECK(s.world.Children(s.world.Roots()[0]).size() == 4); // 2 crates and 2 added doors
    CHECK(s.world.Get<Name>(s.world.Roots()[1]).value == "Door");
}

TEST_CASE("a copy can be reset or made independent") {
    Setup s;
    s.world.CreateEntity("First");
    Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    s.world.CreateEntity("Last");
    s.world.Get<Name>(room).value = "Kitchen";
    s.world.Get<Transform>(room).position = {5, 0, 0};
    const std::string pristine = SceneToText(s.world);
    s.world.DestroyEntity(s.world.Children(room)[0]);
    s.world.Add<Light>(room);
    room = ResetToPrefab(s.world, room);
    CHECK(SceneToText(s.world) == pristine);

    Unpack(s.world, room);
    CHECK_FALSE(FindOriginal(s.world, s.world.Children(room)[0]).has_value());
    s.Update([&] { MakeRoom(s.shelf, true); });
    CHECK(s.world.Find("Window") == kNoEntity);
    CHECK(s.world.Find("Handle") != kNoEntity);
}

TEST_CASE("prefabs can contain models and other prefabs") {
    Setup s;
    // A prefab that begins with a model and adds something to it.
    const Entity room = AddPrefab(s.world, Asset("models/room.glb"));
    s.world.Get<Transform>(room) = {.position = {50, 0, 0}, .scale = {2, 2, 2}};
    s.world.Get<MeshRenderer>(s.world.Children(room)[0]).tint = {0, 0, 1};
    s.world.CreateEntity("Lamp", room);
    s.shelf.Read("prefabs/lit room.prefab", PrefabToText(s.world, room));
    CHECK(s.world.Get<Transform>(room).position == Vec3{50, 0, 0}); // left alone

    // A house with two of these rooms, one of them changed.
    const Entity house = s.world.CreateEntity("House");
    AddPrefab(s.world, Asset("prefabs/lit room.prefab"), house);
    const Entity second = AddPrefab(s.world, Asset("prefabs/lit room.prefab"), house);
    CHECK(s.world.Get<Transform>(second).position == Vec3{});
    CHECK(s.world.Get<Transform>(second).scale == Vec3{2, 2, 2});
    s.world.Get<Transform>(second).position = {0, 4, 0};
    s.world.Get<Name>(ChildWithKey(s.world, second, "Lamp")).value = "Broken lamp";
    s.shelf.Read("prefabs/house.prefab", PrefabToText(s.world, house));

    // A street with a changed house.
    s.world.Clear();
    AddPrefab(s.world, Asset("prefabs/house.prefab"));
    const Entity changed = AddPrefab(s.world, Asset("prefabs/house.prefab"));
    const Entity upper = s.world.Children(changed)[1];
    CHECK(s.world.Get<Name>(ChildWithKey(s.world, upper, "Lamp")).value == "Broken lamp");
    CHECK(s.world.Get<MeshRenderer>(ChildWithKey(s.world, upper, "Door")).tint == Vec3{0, 0, 1});
    s.world.Get<Transform>(ChildWithKey(s.world, upper, "Door")).rotation = {0, 90, 0};
    s.RoundTrip();
    const std::string text = SceneToText(s.world);
    CHECK(text.find("Broken lamp") == std::string::npos); // that is in the prefab

    // A change to the innermost model reaches everything.
    const std::string lit = [&] {
        const Entity copy = AddPrefab(s.world, Asset("prefabs/lit room.prefab"));
        const std::string result = PrefabToText(s.world, copy);
        s.world.DestroyEntity(copy);
        return result;
    }();
    const std::string houseText = PrefabToText(s.world, s.world.Roots()[0]);
    const SceneLoadResult result = s.Update([&] {
        MakeRoom(s.shelf, true);
        s.shelf.Read("prefabs/lit room.prefab", lit);
        s.shelf.Read("prefabs/house.prefab", houseText);
    });
    CHECK(result.warnings.empty());
    int windows = 0;
    for (auto [entity, name] : s.world.View<Name>().each()) {
        windows += name.value == "Window";
    }
    CHECK(windows == 4);
    const Entity newUpper = s.world.Children(s.world.Roots()[1])[1];
    const Entity newDoor = ChildWithKey(s.world, newUpper, "Door");
    CHECK(s.world.Get<Transform>(newDoor).position == Vec3{3, 0, 0});
    CHECK(s.world.Get<Transform>(newDoor).rotation == Vec3{0, 90, 0});
    CHECK(s.world.Get<MeshRenderer>(newDoor).tint == Vec3{0, 0, 1});

    // Making the room independent of the prefab leaves the link to the model.
    Entity copy = AddPrefab(s.world, Asset("prefabs/lit room.prefab"));
    Unpack(s.world, copy);
    CHECK(AssetName(s.world.Get<PrefabLink>(copy).source) == "models/room.glb");
    Unpack(s.world, copy);
    CHECK(s.world.Get<PrefabLink>(copy).source == AssetId::None);

    // A room taken out of a house keeps being a copy of the room.
    REQUIRE(s.world.SetParent(newUpper, kNoEntity));
    const auto original = FindOriginal(s.world, newDoor);
    REQUIRE(original.has_value());
    CHECK(original->copy == newUpper);
    s.RoundTrip();
}

TEST_CASE("prefab files with mistakes are refused or repaired") {
    Setup s;
    CHECK_FALSE(PrefabFromText("nonsense", s.world).Ok());
    CHECK_FALSE(PrefabFromText("{}", s.world).Ok());
    CHECK_FALSE(PrefabFromText(R"({"format": 1})", s.world).Ok());
    CHECK_FALSE(PrefabFromText(R"({"format": 9, "prefab": {}})", s.world).Ok());
    const SceneLoadResult result = SceneFromText(R"({"format": 1, "entities": [
        {"name": "A", "prefab": "models/room.glb", "components": {"Light": 5, "Transform": null},
         "inside": {"Door": 7, "Crate": {"what": 1}}},
        {"name": "B", "prefab": "models/room.glb", "inside": []},
        {"name": "C", "prefab": "models/none.glb", "components": 3, "inside": 4}]})", s.world);
    CHECK(result.Ok());
    CHECK(result.warnings.size() == 4);
    CHECK(s.world.Roots().size() == 3);
    s.RoundTrip();
}
