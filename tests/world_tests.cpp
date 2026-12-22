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

TEST_CASE("an entity can change its parent without moving") {
    World world;
    const Entity ship = world.CreateEntity("Ship");
    world.Get<Transform>(ship) = {.position = {5, 0, 0}, .rotation = {0, 90, 0}, .scale = {2, 2, 2}};
    const Entity box = world.CreateEntity("Box");
    world.Get<Transform>(box) = {.position = {1, 2, 3}, .rotation = {10, 20, 30}};
    const Matrix4 before = world.WorldMatrix(box);

    REQUIRE(world.SetParentInPlace(box, ship));
    const Matrix4 after = world.WorldMatrix(box);
    CHECK(Length(after.origin - before.origin) < 0.0001f);
    CHECK(Length(after.axes[0] - before.axes[0]) < 0.0001f);
    CHECK(world.Get<Transform>(box).scale.x == doctest::Approx(0.5f));
    CHECK_FALSE(world.SetParentInPlace(ship, box));

    // Changing only the order keeps the numbers exactly.
    const Entity other = world.CreateEntity("Other", ship);
    const Vec3 rotation = world.Get<Transform>(box).rotation;
    REQUIRE(world.SetParentInPlace(other, ship, box));
    REQUIRE(world.SetParentInPlace(box, ship, other));
    CHECK(world.Children(ship) == std::vector{box, other});
    CHECK(world.Get<Transform>(box).rotation.x == rotation.x);

    // A parent without any thickness cannot be undone. The numbers stay.
    world.Get<Transform>(ship).scale = {0, 1, 1};
    const Entity last = world.CreateEntity("Last");
    world.Get<Transform>(last).position = {7, 7, 7};
    REQUIRE(world.SetParentInPlace(last, ship));
    CHECK(world.Get<Transform>(last).position.x == 7.0f);
}

TEST_CASE("an entity can be placed before another one") {
    World world;
    const Entity a = world.CreateEntity("A");
    const Entity b = world.CreateEntity("B");
    const Entity c = world.CreateEntity("C");
    REQUIRE(world.SetParent(c, kNoEntity, a));
    CHECK(world.Roots() == std::vector{c, a, b});
    REQUIRE(world.SetParent(c, kNoEntity, c)); // before itself: nothing to do
    CHECK(world.Roots() == std::vector{c, a, b});
    REQUIRE(world.SetParent(c, a, b)); // B is not a child of A, so C comes last
    CHECK(world.Children(a) == std::vector{c});
    CHECK(world.Roots() == std::vector{a, b});
}

TEST_CASE("duplicating copies everything below an entity") {
    World world;
    const Entity room = world.CreateEntity("Room");
    const Entity lamp = world.CreateEntity("Lamp", room);
    world.CreateEntity("Door", room);
    const Entity bulb = world.CreateEntity("Bulb", lamp);
    world.Add(bulb, Light{.intensity = 3.0f});
    world.Get<Transform>(lamp).position = {1, 2, 3};

    const Entity copy = world.DuplicateEntity(lamp);

    REQUIRE(world.Children(room).size() == 3);
    CHECK(world.Children(room)[1] == copy); // directly after the original
    CHECK(world.Get<Name>(copy).value == "Lamp");
    CHECK(world.Get<Transform>(copy).position.y == 2.0f);
    REQUIRE(world.Children(copy).size() == 1);
    const Entity bulbCopy = world.Children(copy)[0];
    CHECK(bulbCopy != bulb);
    CHECK(world.Get<Light>(bulbCopy).intensity == 3.0f);
    world.Get<Light>(bulbCopy).intensity = 1.0f;
    CHECK(world.Get<Light>(bulb).intensity == 3.0f);

    // Many copies, so that the components have to move in memory.
    for (int i = 0; i < 200; ++i) {
        world.DuplicateEntity(room);
    }
    CHECK(world.Roots().size() == 201);
    CHECK(world.Get<Light>(world.Children(world.Children(world.Roots()[200])[0])[0]).intensity ==
          3.0f);
}
