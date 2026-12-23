#include <doctest/doctest.h>

#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/prefab.h"
#include "engine/scene_file.h"
#include "engine/script.h"

using namespace engine;

// The example from PLAN.md.
class Door : public Script {
public:
    float openAngle = 90.0f;
    float speed = 2.0f;

    void OnInteract(Entity) override { opening = true; }

    void OnUpdate(float dt) override {
        if (opening)
            transform().RotateTowardsY(openAngle, speed * dt);
    }

private:
    bool opening = false;
};

REGISTER_SCRIPT(Door, openAngle, speed);

namespace {

std::vector<std::string> events; // what the scripts below did, in order

} // namespace

class Everything : public Script {
public:
    bool yes = true;
    int count = 3;
    float size = 0.5f;
    std::string text = "words";
    Vec3 place{1.0f, 2.0f, 3.0f};
};
REGISTER_SCRIPT(Everything, yes, count, size, text, place);

class Recorder : public Script {
public:
    std::string label;

    ~Recorder() override { events.push_back("end " + label); }
    void OnStart() override { events.push_back("start " + label); }
    void OnUpdate(float) override { events.push_back("update " + label); }
};
REGISTER_SCRIPT(Recorder, label);

class NoValues : public Script {};
REGISTER_SCRIPT(NoValues);

class Child : public Recorder {
public:
    int more = 1;
};
REGISTER_SCRIPT(Child, label, more); // the first one is from the base class

class Broken : public Script {
public:
    void OnUpdate(float) override {
        events.push_back("broken");
        throw std::runtime_error("the list is empty");
    }
};
REGISTER_SCRIPT(Broken);

class Opener : public Script {
public:
    std::string target;
    void OnStart() override { Interact(world().Find(target)); }
};
REGISTER_SCRIPT(Opener, target);

class Spawner : public Script {
public:
    bool destroySelf = false;
    void OnUpdate(float) override {
        const Entity child = world().CreateEntity("New");
        world().Add<Scripts>(child).list.push_back({"Recorder", {{"label", "\"new\""}}});
        if (destroySelf) {
            world().DestroyEntity(entity());
            world().DestroyEntity(entity()); // twice does no harm
        }
    }
};
REGISTER_SCRIPT(Spawner, destroySelf);

class Finder : public Script {
public:
    void OnStart() override {
        const Entity door = world().Find("Door");
        if (Door* found = FindScript<Door>(door)) {
            found->speed = 1000.0f;
        }
        CHECK(FindScript<Recorder>(door) == nullptr);
        CHECK(FindScript<Door>(kNoEntity) == nullptr);
    }
};
REGISTER_SCRIPT(Finder);

namespace {

const std::vector<ScriptType>& Types() {
    static const std::vector<ScriptType> types = [] {
        std::vector<ScriptType> list = detail::GameScripts();
        for (ScriptType& type : list) {
            DescribeSavedFields(type);
        }
        return list;
    }();
    return types;
}

const ScriptType& TypeCalled(const std::string& name) {
    for (const ScriptType& type : Types()) {
        if (type.name == name) {
            return type;
        }
    }
    FAIL("no script called ", name);
    return Types().front();
}

ScriptSlot& AddScript(World& world, Entity entity, const std::string& type,
                      std::map<std::string, std::string> values = {}) {
    Scripts* scripts = world.TryGet<Scripts>(entity);
    scripts = scripts ? scripts : &world.Add<Scripts>(entity);
    scripts->list.push_back({type, std::move(values)});
    return scripts->list.back();
}

// Collects what is written to the Console.
struct LogCatcher {
    std::vector<std::string> lines;
    LogCatcher() {
        SetLogHandler([this](LogLevel, const std::string& text) { lines.push_back(text); });
    }
    ~LogCatcher() { SetLogHandler(nullptr); }
};

struct OnePrefab : PrefabSource {
    World world;
    World* FindPrefab(AssetId) override { return &world; }
};

} // namespace

TEST_CASE("the door from the plan opens at the speed from the Inspector") {
    World world;
    const Entity door = world.CreateEntity("Door");
    AddScript(world, door, "Door", {{"speed", "45.0"}});
    const Entity handle = world.CreateEntity("Handle", door);
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, Types());

    scripts.Update(1.0f);
    CHECK(world.Get<Transform>(door).rotation.y == 0.0f);
    scripts.Interact(handle, kNoEntity); // reaches the door above it
    scripts.Update(1.0f);
    CHECK(world.Get<Transform>(door).rotation.y == doctest::Approx(45.0f));
    for (int i = 0; i < 5; ++i) {
        scripts.Update(1.0f);
    }
    CHECK(world.Get<Transform>(door).rotation.y == 90.0f);
}

TEST_CASE("turning takes the short way") {
    Transform transform{.rotation = {0.0f, 170.0f, 0.0f}};
    transform.RotateTowardsY(-170.0f, 15.0f);
    CHECK(transform.rotation.y == doctest::Approx(185.0f));
    transform.RotateTowardsY(-170.0f, 15.0f);
    CHECK(transform.rotation.y == doctest::Approx(-170.0f));
}

TEST_CASE("scripts describe their values") {
    const ScriptType& type = TypeCalled("Everything");
    REQUIRE(type.fields.size() == 5);
    CHECK(type.fields[0].name == "yes");
    CHECK(type.fields[4].name == "place");
    CHECK(type.fields[1].kind == FieldKind::Integer);
    CHECK(type.fields[3].kind == FieldKind::Text);
    CHECK(TypeCalled("NoValues").fields.empty());

    // Values of a base class work too.
    const auto child = TypeCalled("Child").create();
    TypeCalled("Child").fields[0].set(child.get(), std::string("inherited"));
    CHECK(dynamic_cast<Child&>(*child).label == "inherited");
    events.clear();
}

TEST_CASE("a saved script contains only what was changed") {
    const ScriptType& type = TypeCalled("Everything");
    ScriptSlot slot{"Everything", {}};
    CHECK(std::get<int>(type.savedFields[1].get(&slot)) == 3); // from the code
    CHECK(std::get<std::string>(type.savedFields[3].get(&slot)) == "words");

    type.savedFields[0].set(&slot, false);
    type.savedFields[1].set(&slot, -7);
    type.savedFields[2].set(&slot, 0.1f);
    type.savedFields[3].set(&slot, std::string("žltý \"kľúč\"\n"));
    type.savedFields[4].set(&slot, Vec3{0.1f, -2.0f, 1e6f});
    CHECK(slot.values.size() == 5);
    CHECK(slot.values["size"] == "0.1");

    const auto script = type.create();
    CHECK(ApplySavedValues(type, slot, *script).empty());
    const auto& result = dynamic_cast<Everything&>(*script);
    CHECK_FALSE(result.yes);
    CHECK(result.count == -7);
    CHECK(result.size == 0.1f);
    CHECK(result.text == "žltý \"kľúč\"\n");
    CHECK(result.place == Vec3{0.1f, -2.0f, 1e6f});

    // The variable was an int when the scene was saved, and is a text now.
    slot.values["text"] = "12";
    CHECK(std::get<std::string>(type.savedFields[3].get(&slot)) == "words");
    const auto other = type.create();
    const auto problems = ApplySavedValues(type, slot, *other);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].find("Everything.text") != std::string::npos);
    CHECK(dynamic_cast<Everything&>(*other).text == "words");
}

TEST_CASE("scripts start once, in the order of the Hierarchy") {
    World world;
    const Entity first = world.CreateEntity("First");
    const Entity second = world.CreateEntity("Second");
    const Entity below = world.CreateEntity("Below", first);
    AddScript(world, second, "Recorder", {{"label", "\"c\""}});
    AddScript(world, below, "Recorder", {{"label", "\"b\""}});
    AddScript(world, first, "Recorder", {{"label", "\"a\""}});
    events.clear();
    Input input;
    {
        Physics physics(world);
        Speakers speakers([](AssetId) { return std::nullopt; });
        Audio audio(world, speakers);
        ScriptRunner scripts(world, input, physics, audio, Types());
        scripts.Update(0.1f);
        CHECK(events == std::vector<std::string>{"start a", "start b", "start c", "update a",
                                                 "update b", "update c"});
        events.clear();
        world.DestroyEntity(first);
        scripts.Update(0.1f);
        // Which of the two ends first is up to the compiler.
        CHECK(events.size() == 3);
        CHECK(std::set<std::string>(events.begin(), events.end()) ==
              std::set<std::string>{"update c", "end a", "end b"});
        CHECK(scripts.Find(second, "Recorder") != nullptr);
        CHECK(scripts.Find(second, "Door") == nullptr);
        CHECK(scripts.Find(first, "Recorder") == nullptr);

        // Removing a script in the Inspector stops it.
        world.Get<Scripts>(second).list.clear();
        scripts.Update(0.1f);
        CHECK(scripts.ScriptsOf(second).empty());
        AddScript(world, second, "Recorder", {{"label", "\"d\""}});
        events.clear();
        scripts.Update(0.1f);
        CHECK(events == std::vector<std::string>{"start d", "update d"});
        events.clear();
    }
    CHECK(events == std::vector<std::string>{"end d"});
}

TEST_CASE("scripts can add and destroy entities while they run") {
    World world;
    AddScript(world, world.CreateEntity("Spawner"), "Spawner", {{"destroySelf", "true"}});
    AddScript(world, world.CreateEntity("Other"), "Recorder", {{"label", "\"other\""}});
    events.clear();
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, Types());
    scripts.Update(0.1f);
    CHECK(world.Find("Spawner") == kNoEntity);
    CHECK(events == std::vector<std::string>{"start other", "update other"});
    events.clear();
    scripts.Update(0.1f);
    CHECK(events == std::vector<std::string>{"start new", "update other", "update new"});
}

TEST_CASE("scripts find each other and interact") {
    World world;
    const Entity finder = world.CreateEntity("Finder");
    AddScript(world, finder, "Finder");
    AddScript(world, finder, "Opener", {{"target", "\"Door\""}});
    const Entity door = world.CreateEntity("Door"); // starts after the finder
    AddScript(world, door, "Door");
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, Types());
    scripts.Update(0.05f);
    CHECK(world.Get<Transform>(door).rotation.y == doctest::Approx(50.0f));
}

class Listener : public Script {
public:
    void OnDamage(float amount, Entity attacker) override {
        events.push_back("damage " + std::to_string(static_cast<int>(amount)) + " from " +
                         world().Get<Name>(attacker).value);
    }
    void OnTriggerEnter(Entity other) override { Tell(" enters ", other); }
    void OnTriggerExit(Entity other) override { Tell(" leaves ", other); }

private:
    void Tell(const std::string& what, Entity other) {
        events.push_back(world().Get<Name>(entity()).value + ": " +
                         (world().IsValid(other) ? world().Get<Name>(other).value : "?") + what);
    }
};
REGISTER_SCRIPT(Listener);

class Shooter : public Script {
public:
    void OnStart() override {
        const RayHit hit = physics().Raycast(transform().position, {0, 0, -1}, 10.0f, entity());
        Damage(hit.entity, 3.0f);
    }
};
REGISTER_SCRIPT(Shooter);

TEST_CASE("scripts shoot, and hear about damage and triggers") {
    World world;
    const Entity shooter = world.CreateEntity("Shooter");
    world.Add(shooter, Collider{.shape = Collider::Shape::Box});
    AddScript(world, shooter, "Shooter");
    // The script is on the parent, and the shot hits a part of it.
    const Entity target = world.CreateEntity("Target");
    AddScript(world, target, "Listener");
    const Entity part = world.CreateEntity("Part", target);
    world.Get<Transform>(part).position = {0, 0, -5};
    world.Add(part, Collider{.shape = Collider::Shape::Box});

    const Entity zone = world.CreateEntity("Zone");
    world.Get<Transform>(zone).position = {20, 0, 0};
    world.Add(zone, Collider{.shape = Collider::Shape::Box, .size = {4, 4, 4}, .trigger = true});
    AddScript(world, zone, "Listener");
    const Entity visitor = world.CreateEntity("Visitor");
    world.Get<Transform>(visitor).position = {20, 0, 0};
    world.Add<CharacterController>(visitor);
    AddScript(world, visitor, "Listener");

    events.clear();
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, Types());
    scripts.Update(0.01f);
    CHECK(events == std::vector<std::string>{"damage 3 from Shooter", "Zone: Visitor enters ",
                                             "Visitor: Zone enters "});
    events.clear();
    world.Get<Transform>(visitor).position = {40, 0, 0};
    scripts.Update(0.01f);
    CHECK(events ==
          std::vector<std::string>{"Zone: Visitor leaves ", "Visitor: Zone leaves "});

    world.Get<Transform>(visitor).position = {20, 0, 0};
    scripts.Update(0.01f);
    events.clear();
    world.DestroyEntity(visitor);
    scripts.Update(0.01f);
    CHECK(events == std::vector<std::string>{"Zone: ? leaves "});
}

TEST_CASE("a mistake in a script stops only that script") {
    World world;
    const Entity entity = world.CreateEntity("Radio");
    AddScript(world, entity, "Broken");
    AddScript(world, entity, "Recorder", {{"label", "\"fine\""}});
    AddScript(world, entity, "Deleted");
    AddScript(world, world.CreateEntity("Another"), "Deleted");
    events.clear();
    const LogCatcher log;
    Input input;
    Physics physics(world);
    Speakers speakers([](AssetId) { return std::nullopt; });
    Audio audio(world, speakers);
    ScriptRunner scripts(world, input, physics, audio, Types());
    scripts.Update(0.1f);
    scripts.Update(0.1f);
    CHECK(events == std::vector<std::string>{"start fine", "broken", "update fine", "update fine"});
    REQUIRE(log.lines.size() == 2);
    CHECK(log.lines[0].find("no script called Deleted") != std::string::npos);
    CHECK(log.lines[1].find("Radio") != std::string::npos);
    CHECK(log.lines[1].find("the list is empty") != std::string::npos);
}

TEST_CASE("scenes save scripts, also without the game code") {
    World world;
    const Entity entity = world.CreateEntity("Door");
    AddScript(world, entity, "Door", {{"speed", "2.5"}});
    AddScript(world, entity, "NoLongerInTheCode", {{"list", "[1, 2]"}, {"text", "\"ž\""}});
    AddScript(world, entity, "NoValues");
    const std::string text = SceneToText(world);
    CHECK(text.find("\"speed\": 2.5") != std::string::npos);

    World loaded;
    const SceneLoadResult result = SceneFromText(text, loaded);
    CHECK(result.Ok());
    CHECK(result.warnings.empty());
    CHECK(SceneToText(loaded) == text);
    const auto& list = loaded.Get<Scripts>(loaded.Find("Door")).list;
    REQUIRE(list.size() == 3);
    CHECK(list[0].type == "Door");
    CHECK(list[0].values.at("speed") == "2.5");

    // An object without scripts looks as it did before there were scripts.
    World plain;
    plain.CreateEntity("Plain");
    CHECK(SceneToText(plain).find("scripts") == std::string::npos);

    World broken;
    const auto problems = SceneFromText(
        R"({"format": 1, "entities": [{"name": "A", "components": {}, "scripts": []},
            {"name": "B", "components": {}, "scripts": {"Door": 3}}]})",
        broken);
    CHECK(problems.Ok());
    CHECK(problems.warnings.size() == 2);
}

TEST_CASE("a copy of a prefab saves only the differences in its scripts") {
    OnePrefab source;
    const Entity original = source.world.CreateEntity("Door");
    AddScript(source.world, original, "Door", {{"speed", "5.0"}, {"openAngle", "80.0"}});
    AddScript(source.world, original, "NoValues");
    AssignPrefabKeys(source.world);
    World world;
    world.prefabs = &source;
    const Entity copy = AddPrefab(world, Asset("prefabs/door.prefab"));
    REQUIRE(copy != kNoEntity);
    CHECK(SceneToText(world).find("scripts") == std::string::npos);

    Scripts& scripts = world.Get<Scripts>(copy);
    scripts.Find("Door")->values["speed"] = "7.0";
    scripts.Find("Door")->values.erase("openAngle"); // back to the value from the code
    std::erase_if(scripts.list, [](const auto& slot) { return slot.type == "NoValues"; });
    AddScript(world, copy, "Recorder");
    const std::string text = SceneToText(world);

    // The prefab gets one more value, which the copy did not change.
    source.world.Get<Scripts>(original).Find("Door")->values["other"] = "1";
    World loaded;
    loaded.prefabs = &source;
    CHECK(SceneFromText(text, loaded).warnings.empty());
    CHECK(SceneToText(loaded) == text);
    Scripts& read = loaded.Get<Scripts>(loaded.Roots()[0]);
    REQUIRE(read.list.size() == 2);
    CHECK(read.Find("Recorder"));
    const std::map<std::string, std::string> expected = {{"speed", "7.0"}, {"other", "1"}};
    CHECK(read.Find("Door")->values == expected);

    // While the file is missing, everything is kept as it is.
    World lonely;
    CHECK(SceneFromText(text, lonely).Ok());
    CHECK(SceneToText(lonely).find("\"speed\": 7.0") != std::string::npos);
    World again;
    again.prefabs = &source;
    CHECK(SceneFromText(SceneToText(lonely), again).Ok());
    CHECK(again.Get<Scripts>(again.Roots()[0]).Find("Door")->values == expected);
}
