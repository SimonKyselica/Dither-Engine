#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "engine/component_types.h"
#include "engine/scene_file.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

// A value that differs from the default, and from other calls, for any field of an
// object that is still new.
FieldValue UnusualValue(const Field& field, const void* object, float seed) {
    switch (field.kind) {
    case FieldKind::Bool:
        return !std::get<bool>(field.get(object));
    case FieldKind::Float:
        return seed / 3.0f;
    case FieldKind::Integer:
        return static_cast<int>(seed) + 1000;
    case FieldKind::Text:
    case FieldKind::Animation:
        return "text " + std::to_string(seed);
    case FieldKind::Vector:
    case FieldKind::Color:
        return Vec3{seed * 0.1f, -seed / 7.0f, seed * 1234.567f};
    case FieldKind::Choice:
        return static_cast<int>(field.choices.size()) - 1;
    case FieldKind::Mesh:
    case FieldKind::Material:
    case FieldKind::Texture:
    case FieldKind::Sound:
        return Asset("some folder/žltá stena \"" + std::to_string(seed) + "\"");
    }
    return false;
}

bool SameValue(const FieldValue& a, const FieldValue& b) {
    if (const auto* v = std::get_if<Vec3>(&a)) {
        const Vec3 w = std::get<Vec3>(b);
        return v->x == w.x && v->y == w.y && v->z == w.z; // exact on purpose
    }
    return std::visit(
        [&b](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, Vec3>) {
                return false;
            } else {
                return value == std::get<T>(b);
            }
        },
        a);
}

void CheckSameFields(const std::vector<Field>& fields, const void* a, const void* b) {
    for (const Field& field : fields) {
        CAPTURE(field.name);
        CHECK(SameValue(field.get(a), field.get(b)));
    }
}

void CheckSameEntities(World& a, const std::vector<Entity>& listA, World& b,
                       const std::vector<Entity>& listB) {
    REQUIRE(listA.size() == listB.size());
    for (std::size_t i = 0; i < listA.size(); ++i) {
        CHECK(a.Get<Name>(listA[i]).value == b.Get<Name>(listB[i]).value);
        for (const ComponentType& type : ComponentTypes()) {
            CAPTURE(type.name);
            const void* first = type.find(a, listA[i]);
            const void* second = type.find(b, listB[i]);
            REQUIRE((first != nullptr) == (second != nullptr));
            if (first) {
                CheckSameFields(type.fields, first, second);
            }
        }
        CheckSameEntities(a, a.Children(listA[i]), b, b.Children(listB[i]));
    }
}

void CheckSameScene(World& a, World& b) {
    CheckSameFields(EnvironmentFields(), &a.environment, &b.environment);
    CheckSameEntities(a, a.Roots(), b, b.Roots());
}

// A scene that uses every component and changes every field.
void FillWorld(World& world) {
    float seed = 1.0f;
    for (const Field& field : EnvironmentFields()) {
        field.set(&world.environment, UnusualValue(field, &world.environment, seed++));
    }
    Entity parent = kNoEntity;
    for (const char* name : {"Škriatok", "quote \" and \\ slash", "", "line\nbreak"}) {
        parent = world.CreateEntity(name, parent);
        world.CreateEntity("empty sibling", world.Parent(parent));
        for (const ComponentType& type : ComponentTypes()) {
            void* component = type.add(world, parent);
            for (const Field& field : type.fields) {
                field.set(component, UnusualValue(field, component, seed++));
            }
        }
    }
}

struct TemporaryFolder {
    fs::path path = fs::temp_directory_path() /
                    ("dither-scenes-" + std::to_string(std::random_device{}()));
    TemporaryFolder() { fs::create_directories(path); }
    ~TemporaryFolder() { fs::remove_all(path); }
};

std::string ReadFile(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string OneEntity(const std::string& components) {
    return R"({"format": 1, "entities": [{"name": "Lamp", "components": )" + components + "}]}";
}

} // namespace

TEST_CASE("every component type is described, and every field really changes") {
    // Name, PrefabLink and Scripts are special.
    CHECK(ComponentTypes().size() + 3 == std::tuple_size_v<AllComponents>);

    World changed;
    FillWorld(changed);
    World fresh;
    const Entity entity = fresh.CreateEntity("Fresh");
    for (const ComponentType& type : ComponentTypes()) {
        const void* standard = type.add(fresh, entity);
        const void* unusual = type.find(changed, changed.Roots()[0]);
        for (const Field& field : type.fields) {
            CAPTURE(type.name);
            CAPTURE(field.name);
            CHECK_FALSE(SameValue(field.get(standard), field.get(unusual)));
        }
    }
}

TEST_CASE("a saved scene loads back identical") {
    const TemporaryFolder folder;
    const fs::path file = folder.path / fs::path(u8"moja scéna.scene");
    World original;
    FillWorld(original);
    std::string error;
    REQUIRE_MESSAGE(SaveScene(original, file, error), error);

    World loaded;
    loaded.CreateEntity("This must disappear");
    const SceneLoadResult result = LoadScene(file, loaded);

    REQUIRE_MESSAGE(result.Ok(), result.error);
    CHECK(result.warnings.empty());
    CheckSameScene(original, loaded);
    CHECK(SceneToText(loaded) == ReadFile(file)); // to the letter
    CHECK(std::distance(fs::directory_iterator(folder.path), {}) == 1); // no leftovers
}

TEST_CASE("difficult numbers survive exactly") {
    using Limits = std::numeric_limits<float>;
    World world;
    const Entity entity = world.CreateEntity("Numbers");
    Vec3& position = world.Get<Transform>(entity).position;
    std::mt19937 random(1234);
    std::uniform_int_distribution<std::uint32_t> anyBits;

    int checked = 0;
    const auto check = [&](Vec3 value) {
        position = value;
        World loaded;
        REQUIRE(SceneFromText(SceneToText(world), loaded).Ok());
        const Vec3 result = loaded.Get<Transform>(loaded.Roots()[0]).position;
        CHECK(result.x == value.x);
        CHECK(result.y == value.y);
        CHECK(result.z == value.z);
        ++checked;
    };
    check({0.1f, 1.0f / 3.0f, 16777217.0f});
    check({Limits::max(), Limits::lowest(), Limits::min()});
    check({Limits::denorm_min(), Limits::epsilon(), 1e-20f});
    for (int i = 0; i < 2000; ++i) {
        float values[3];
        for (float& value : values) {
            do {
                const std::uint32_t bits = anyBits(random);
                std::memcpy(&value, &bits, sizeof(value));
            } while (!std::isfinite(value));
        }
        check({values[0], values[1], values[2]});
    }
    CHECK(checked == 2003);
}

TEST_CASE("bad files are refused and leave the world alone") {
    World world;
    world.CreateEntity("Still here");
    const std::string before = SceneToText(world);
    const auto refuse = [&](const char* text, const char* reason) {
        CAPTURE(text);
        const SceneLoadResult result = SceneFromText(text, world);
        CHECK_FALSE(result.Ok());
        CHECK_MESSAGE(result.error.find(reason) != std::string::npos, result.error);
        CHECK(SceneToText(world) == before);
    };

    refuse("", "not valid JSON");
    refuse("{\"format\": 1, \"entities\": [", "not valid JSON");
    refuse("[1, 2]", "not a scene");
    refuse("{\"entities\": []}", "not a scene");
    refuse("{\"format\": \"one\", \"entities\": []}", "not a scene");
    refuse("{\"format\": 2, \"entities\": []}", "different version");
    refuse("{\"format\": 1}", "no list of entities");
    refuse("{\"format\": 1, \"entities\": 5}", "no list of entities");

    CHECK_FALSE(LoadScene("does-not-exist.scene", world).Ok());
    CHECK(SceneToText(world) == before);
}

TEST_CASE("missing fields get default values") {
    World world;
    const auto result = SceneFromText(OneEntity(R"({"Light": {"range": 3}})"), world);
    REQUIRE(result.Ok());
    CHECK(result.warnings.empty());
    const Entity lamp = world.Find("Lamp");
    CHECK(world.Get<Light>(lamp).range == 3.0f);
    CHECK(world.Get<Light>(lamp).intensity == Light{}.intensity);
    CHECK(world.Get<Transform>(lamp).scale.x == 1.0f);
}

TEST_CASE("parts that make no sense give a warning and a default value") {
    const char* const broken[] = {
        R"({"Light": {"range": "far"}})",
        R"({"Light": {"range": null}})",
        R"({"Light": {"type": "Candle"}})",
        R"({"Light": {"type": 0}})",
        R"({"Light": {"color": [1, 2]}})",
        R"({"Light": {"color": [1, 2, "3"]}})",
        R"({"Light": {"brightness": 2}})",
        R"({"Light": 5})",
        R"({"Teleporter": {}})",
        R"({"MeshRenderer": {"lit": 1}})",
        R"({"MeshRenderer": {"mesh": 7}})",
        R"([])",
    };
    for (const char* components : broken) {
        CAPTURE(components);
        World world;
        const SceneLoadResult result = SceneFromText(OneEntity(components), world);
        CHECK(result.Ok());
        REQUIRE(result.warnings.size() == 1);
        CHECK(result.warnings[0].find("Lamp") == 0);
        const Entity lamp = world.Find("Lamp");
        REQUIRE(world.IsValid(lamp));
        if (const Light* light = world.TryGet<Light>(lamp)) {
            CHECK(light->range == Light{}.range);
            CHECK(light->type == Light{}.type);
            CHECK(light->color.x == 1.0f);
        }
    }
}

TEST_CASE("a failed save keeps the old file") {
    const TemporaryFolder folder;
    World world;
    std::string error;
    // A missing folder is created, but not when a file is in its place.
    CHECK(SaveScene(world, folder.path / "a.scene", error));
    CHECK_FALSE(SaveScene(world, folder.path / "a.scene" / "b.scene", error));
    CHECK(error.find("Cannot write") != std::string::npos);

    // A folder with the scene's name cannot be replaced by a file.
    const fs::path blocked = folder.path / "blocked.scene";
    fs::create_directories(blocked / "inside");
    CHECK_FALSE(SaveScene(world, blocked, error));
    CHECK(fs::exists(blocked / "inside"));
    CHECK(std::distance(fs::directory_iterator(folder.path), {}) == 2); // no .tmp left
}

TEST_CASE("the sandbox scene loads without problems and is saved the same way") {
    World world;
    const SceneLoadResult result = LoadScene(SANDBOX_SCENE, world);
    REQUIRE_MESSAGE(result.Ok(), result.error);
    CHECK(result.warnings.empty());
    CHECK(world.IsValid(world.Find("Cube")));
    CHECK(world.IsValid(world.Find("Satellite")));
    CHECK(SceneToText(world) == ReadFile(SANDBOX_SCENE));
}
