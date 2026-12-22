#include <doctest/doctest.h>

#include <cmath>
#include <vector>

#include "engine/world.h"

using namespace engine;

TEST_CASE("a new entity has a name and a default transform") {
    World world;
    const Entity entity = world.CreateEntity("Door");

    CHECK(world.IsValid(entity));
    CHECK(world.Get<Name>(entity).value == "Door");
    CHECK(world.Get<Transform>(entity).position.x == 0.0f);
    CHECK(world.Get<Transform>(entity).scale.y == 1.0f);
}

TEST_CASE("entities can be found by name") {
    World world;
    world.CreateEntity("Door");
    const Entity key = world.CreateEntity("Key");

    CHECK(world.Find("Key") == key);
    CHECK(world.Find("Missing") == kNoEntity);
}

TEST_CASE("a destroyed entity is no longer valid, even if its slot is reused") {
    World world;
    const Entity old = world.CreateEntity("Old");
    world.DestroyEntity(old);
    const Entity next = world.CreateEntity("New");

    CHECK_FALSE(world.IsValid(old));
    CHECK(world.IsValid(next));
    CHECK(world.Find("Old") == kNoEntity);
}

TEST_CASE("children move, turn and scale with their parents") {
    World world;
    const Entity ship = world.CreateEntity("Ship");
    const Entity mast = world.CreateEntity("Mast", ship);
    const Entity flag = world.CreateEntity("Flag", mast);
    world.Get<Transform>(ship) = {.position = {10, 0, 0}, .rotation = {0, 90, 0}};
    world.Get<Transform>(mast) = {.position = {0, 5, 0}, .scale = {2, 2, 2}};
    world.Get<Transform>(flag).position = {1, 0, 0};

    // A quarter turn to the left makes the ship's +X point along the world's -Z.
    const Vec3 tip = world.WorldMatrix(flag).origin;
    CHECK(tip.x == doctest::Approx(10.0f));
    CHECK(tip.y == doctest::Approx(5.0f));
    CHECK(tip.z == doctest::Approx(-2.0f));
    CHECK(Length(world.WorldMatrix(flag).axes[1]) == doctest::Approx(2.0f));
}

TEST_CASE("rotation is around Z first, then X, then Y") {
    const Matrix4 matrix = ToMatrix({.rotation = {90, 90, 90}});
    const Vec3 x = matrix.Direction({1, 0, 0}); // Z: to +Y, X: to +Z, Y: to +X
    CHECK(x.x == doctest::Approx(1.0f));
    CHECK(std::abs(x.y) < 0.0001f);
    CHECK(std::abs(x.z) < 0.0001f);
}

TEST_CASE("entities stay in the order they were added") {
    World world;
    const Entity a = world.CreateEntity("A");
    const Entity b = world.CreateEntity("B");
    const Entity a1 = world.CreateEntity("A1", a);
    const Entity a2 = world.CreateEntity("A2", a);

    CHECK(world.Roots() == std::vector{a, b});
    CHECK(world.Children(a) == std::vector{a1, a2});
    CHECK(world.Parent(a2) == a);
    CHECK(world.Parent(a) == kNoEntity);

    REQUIRE(world.SetParent(a1, b));
    REQUIRE(world.SetParent(a2, kNoEntity));
    CHECK(world.Children(a).empty());
    CHECK(world.Children(b) == std::vector{a1});
    CHECK(world.Roots() == std::vector{a, b, a2});
}

TEST_CASE("an entity cannot be placed below itself") {
    World world;
    const Entity top = world.CreateEntity("Top");
    const Entity middle = world.CreateEntity("Middle", top);
    const Entity bottom = world.CreateEntity("Bottom", middle);

    CHECK_FALSE(world.SetParent(top, bottom));
    CHECK_FALSE(world.SetParent(top, top));
    CHECK(world.Parent(top) == kNoEntity);
    CHECK(world.Children(bottom).empty());
    CHECK(world.SetParent(bottom, top));
}

TEST_CASE("destroying an entity destroys everything below it") {
    World world;
    const Entity keep = world.CreateEntity("Keep");
    const Entity top = world.CreateEntity("Top", keep);
    const Entity child = world.CreateEntity("Child", top);
    const Entity grandchild = world.CreateEntity("Grandchild", child);

    world.DestroyEntity(top);

    CHECK(world.IsValid(keep));
    CHECK(world.Children(keep).empty());
    CHECK_FALSE(world.IsValid(top));
    CHECK_FALSE(world.IsValid(child));
    CHECK_FALSE(world.IsValid(grandchild));
    CHECK(world.Find("Grandchild") == kNoEntity);
}

TEST_CASE("asset names keep their number") {
    const AssetId brick = Asset("tests/brick");
    CHECK(brick != AssetId::None);
    CHECK(Asset("tests/brick") == brick);
    CHECK(Asset("tests/Brick") != brick);
    CHECK(AssetName(brick) == "tests/brick");
    CHECK(Asset("") == AssetId::None);
    CHECK(AssetName(AssetId::None).empty());
}
