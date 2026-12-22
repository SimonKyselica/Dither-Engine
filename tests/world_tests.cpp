#include <doctest/doctest.h>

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
