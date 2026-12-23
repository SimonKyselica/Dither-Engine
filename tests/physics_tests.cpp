#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "engine/log.h"
#include "engine/mesh.h"
#include "engine/physics.h"

using namespace engine;

namespace {

using Shape = Collider::Shape;

// Meshes that the tests made, in place of a renderer.
std::map<AssetId, MeshData> meshes;

std::vector<Vec3> ReadMesh(AssetId id) {
    std::vector<Vec3> corners;
    if (const auto found = meshes.find(id); found != meshes.end()) {
        for (const auto index : found->second.indices) {
            corners.push_back(found->second.vertices[index].position);
        }
    }
    return corners;
}

AssetId FloorMesh() {
    MeshData mesh;
    AddQuad(mesh, {-5, 0, 5}, {10, 0, 0}, {0, 0, -10}, 10, 10, {1, 1});
    meshes[Asset("test/floor")] = mesh;
    return Asset("test/floor");
}

AssetId CubeMesh() {
    MeshData mesh;
    AddBox(mesh, {}, {1, 1, 1}, 0.5f, 1.0f);
    meshes[Asset("test/cube")] = mesh;
    return Asset("test/cube");
}

// A small level with a floor at height 0.
struct Level {
    World world;
    Entity floor = AddBox("Floor", {0, -0.5f, 0}, {100, 1, 100});

    Entity AddBox(const std::string& name, Vec3 position, Vec3 size, Vec3 rotation = {}) {
        const Entity entity = world.CreateEntity(name);
        world.Get<Transform>(entity) = {.position = position, .rotation = rotation};
        world.Add(entity, Collider{.shape = Shape::Box, .size = size});
        return entity;
    }

    Entity AddCrate(const std::string& name, Vec3 position) {
        const Entity entity = AddBox(name, position, {1, 1, 1});
        world.Add<RigidBody>(entity);
        return entity;
    }

    Entity AddPlayer(Vec3 position) {
        const Entity entity = world.CreateEntity("Player");
        world.Get<Transform>(entity).position = position;
        world.Add<CharacterController>(entity);
        return entity;
    }

    Vec3 PlaceOf(Entity entity) const { return world.WorldMatrix(entity).origin; }
    CharacterController& Body(Entity entity) { return world.Get<CharacterController>(entity); }

    // Walks with a steady speed, like a player who holds a key.
    void Walk(Physics& physics, Entity player, Vec3 velocity, float seconds, float fps = 60.0f) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * fps)); ++i) {
            Body(player).velocity.x = velocity.x;
            Body(player).velocity.z = velocity.z;
            physics.Update(1.0f / fps);
        }
    }
};

void Wait(Physics& physics, float seconds) {
    for (int i = 0; i < static_cast<int>(std::lround(seconds * 60.0f)); ++i) {
        physics.Update(1.0f / 60.0f);
    }
}

struct LogCatcher {
    std::vector<std::string> lines;
    LogCatcher() {
        SetLogHandler([this](LogLevel, const std::string& text) { lines.push_back(text); });
    }
    ~LogCatcher() { SetLogHandler(nullptr); }
};

} // namespace

TEST_CASE("a crate falls on the floor, and further when the floor goes away") {
    const LogCatcher log;
    Level level;
    const Entity crate = level.AddCrate("Crate", {0, 3, 0});
    level.world.Get<Transform>(crate).rotation = {0, 30, 0};
    Physics physics(level.world);
    physics.Update(0.1f);
    CHECK(level.PlaceOf(crate).y < 2.99f);
    Wait(physics, 3.0f);
    CHECK(level.PlaceOf(crate).y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(level.world.Get<Transform>(crate).rotation.y == doctest::Approx(30.0f).epsilon(0.05));
    CHECK(level.world.Get<Transform>(crate).scale == Vec3{1, 1, 1});

    // It is asleep by now, but wakes up when the floor is moved or removed.
    level.world.Get<Transform>(level.floor).position.y = -5.0f;
    Wait(physics, 2.0f);
    CHECK(level.PlaceOf(crate).y == doctest::Approx(-4.0f).epsilon(0.05));
    level.world.DestroyEntity(level.floor);
    Wait(physics, 1.0f);
    CHECK(level.PlaceOf(crate).y < -6.0f);
    CHECK(log.lines.empty());
}

TEST_CASE("things stand on meshes, even when these are upside down, mirrored or stretched") {
    const AssetId mesh = FloorMesh();
    for (const Transform placement :
         {Transform{}, Transform{.rotation = {180, 0, 0}}, Transform{.scale = {-1, 1, 1}},
          Transform{.scale = {3, 1, 0.5f}}, Transform{.rotation = {0, 45, 0}, .scale = {2, 2, 2}}}) {
        World world;
        const Entity floor = world.CreateEntity("Floor");
        world.Get<Transform>(floor) = placement;
        world.Add(floor, MeshRenderer{.mesh = mesh});
        world.Add<Collider>(floor);
        const Entity crate = world.CreateEntity("Crate");
        world.Get<Transform>(crate).position = {1, 2, 1};
        world.Add(crate, MeshRenderer{.mesh = CubeMesh()});
        world.Add<Collider>(crate);
        world.Add<RigidBody>(crate);
        const Entity player = world.CreateEntity("Player");
        world.Get<Transform>(player).position = {-1, 1, -1};
        world.Add<CharacterController>(player);
        Physics physics(world, ReadMesh);
        Wait(physics, 3.0f);
        CHECK(world.Get<Transform>(crate).position.y == doctest::Approx(0.5f).epsilon(0.05));
        CHECK(std::abs(world.Get<Transform>(player).position.y) < 0.05f);
        CHECK(world.Get<CharacterController>(player).onGround);
        CHECK(physics.Raycast({0, 5, 0}, {0, -1, 0}, 10.0f).position.y ==
              doctest::Approx(0.0f).epsilon(0.001));
    }
}

TEST_CASE("a character stands still, and walks equally far at every frame rate") {
    for (const float fps : {20.0f, 30.0f, 60.0f, 144.0f, 400.0f}) {
        CAPTURE(fps);
        Level level;
        const Entity player = level.AddPlayer({0, 0.5f, 0});
        Physics physics(level.world);
        level.Walk(physics, player, {}, 2.0f, fps);
        const Vec3 start = level.PlaceOf(player);
        CHECK(level.Body(player).onGround);
        CHECK(std::abs(start.y) < 0.05f);
        level.Walk(physics, player, {}, 3.0f, fps);
        CHECK(Length(level.PlaceOf(player) - start) < 0.001f);
        level.Walk(physics, player, {2.0f, 0, 0}, 2.0f, fps);
        CHECK(level.PlaceOf(player).x == doctest::Approx(4.0f).epsilon(0.01));
        CHECK(level.Body(player).velocity.x == doctest::Approx(2.0f).epsilon(0.01));
    }
}

TEST_CASE("walls stop a character, who slides along them") {
    Level level;
    level.AddBox("Wall", {0, 1.5f, -3}, {20, 3, 0.2f});
    const Entity player = level.AddPlayer({0, 0, 0});
    Physics physics(level.world);
    level.Walk(physics, player, {0, 0, -5}, 2.0f);
    CHECK(level.PlaceOf(player).z == doctest::Approx(-2.6f).epsilon(0.02));
    CHECK(std::abs(level.Body(player).velocity.z) < 0.05f);
    level.Walk(physics, player, {2, 0, -2}, 1.0f);
    CHECK(level.PlaceOf(player).x == doctest::Approx(2.0f).epsilon(0.05));
    CHECK(level.PlaceOf(player).z == doctest::Approx(-2.6f).epsilon(0.02));
    // Even a huge speed does not get through.
    level.Walk(physics, player, {0, 0, -300}, 0.5f);
    CHECK(level.PlaceOf(player).z > -2.8f);
}

TEST_CASE("a character climbs stairs, but no high steps") {
    for (const float fps : {30.0f, 60.0f, 144.0f}) {
        CAPTURE(fps);
        Level level;
        for (int i = 0; i < 6; ++i) {
            const float height = 0.25f * static_cast<float>(i + 1);
            level.AddBox("Step", {0, height / 2, -1.5f - 0.3f * static_cast<float>(i)},
                         {2, height, 0.3f});
        }
        level.AddBox("Landing", {0, 0.75f, -5}, {2, 1.5f, 3.7f});
        level.AddBox("High step", {10, 0.3f, -3}, {2, 0.6f, 2});
        const Entity player = level.AddPlayer({0, 0, 0});
        Physics physics(level.world);
        level.Walk(physics, player, {0, 0, -2}, 2.0f, fps);
        CHECK(level.PlaceOf(player).y == doctest::Approx(1.5f).epsilon(0.03));
        CHECK(level.Body(player).onGround);
        // Down again without flying.
        for (int i = 0; i < 6; ++i) {
            level.Walk(physics, player, {0, 0, 2}, 0.3f, fps);
            CHECK(level.Body(player).onGround);
        }
        level.Walk(physics, player, {0, 0, 2}, 0.5f, fps);
        CHECK(std::abs(level.PlaceOf(player).y) < 0.05f);

        level.world.Get<Transform>(player).position = {10, 0, 0};
        level.Walk(physics, player, {0, 0, -2}, 2.0f, fps);
        CHECK(std::abs(level.PlaceOf(player).y) < 0.05f);
        CHECK(level.PlaceOf(player).z > -1.8f);

        // Somebody with short legs.
        level.Body(player).stepHeight = 0.1f;
        level.world.Get<Transform>(player).position = {0, 0, 0};
        level.Walk(physics, player, {0, 0, -2}, 2.0f, fps);
        CHECK(std::abs(level.PlaceOf(player).y) < 0.05f);
    }
}

TEST_CASE("stairs and slopes do not slow a character down") {
    for (const float fps : {30.0f, 50.0f, 60.0f, 144.0f}) {
        CAPTURE(fps);
        Level level;
        for (int i = 0; i < 20; ++i) {
            const float height = 0.25f * static_cast<float>(i + 1);
            level.AddBox("Step", {0, height / 2, -1.5f - 0.3f * static_cast<float>(i)},
                         {2, height, 0.3f});
        }
        level.AddBox("Hill", {10, 0, -5}, {4, 0.2f, 12}, {30, 0, 0});
        for (const float x : {0.0f, 10.0f}) {
            CAPTURE(x);
            const Entity player = level.AddPlayer({x, 0, 0});
            Physics physics(level.world);
            float slowest = 100.0f;
            for (int i = 0; i < static_cast<int>(2.6f * fps); ++i) {
                const float before = level.PlaceOf(player).z;
                level.Walk(physics, player, {0, 0, -2.5f}, 1.0f / fps, fps);
                slowest = std::min(slowest, (before - level.PlaceOf(player).z) * fps);
            }
            CHECK(level.PlaceOf(player).y > 1.0f);
            CHECK(slowest > 1.875f); // it does not stumble at any step
            level.world.DestroyEntity(player);
        }
    }
}

TEST_CASE("nobody trips on stairs from Blender, wherever they start") {
    // The edges of a mesh are harder than those of a Box. Whether something goes wrong
    // depends on tiny differences, which are not the same on every processor.
    MeshData mesh;
    for (int i = 0; i < 5; ++i) {
        const float height = 1.25f - 0.25f * static_cast<float>(i);
        AddBox(mesh, {0, height / 2, 0.3f * static_cast<float>(i) + 0.15f}, {1.8f, height, 0.3f},
               1.5f, 1.0f);
    }
    AddBox(mesh, {0, 0.75f, -1.75f}, {1.8f, 1.5f, 3.5f}, 1.5f, 1.0f);
    meshes[Asset("test/stairs")] = mesh;

    for (const float fps : {30.0f, 50.0f, 60.0f, 144.0f}) {
        for (const float speed : {2.5f, 5.0f}) {
            CAPTURE(fps);
            CAPTURE(speed);
            float mostLost = 0.0f; // seconds
            float highestHop = 0.0f;
            for (int start = 0; start < 40; ++start) {
                Level level;
                const Entity stairs = level.world.CreateEntity("Stairs");
                level.world.Add(stairs, MeshRenderer{.mesh = Asset("test/stairs")});
                level.world.Add<Collider>(stairs);
                const float from = 2.2f + 0.0025f * static_cast<float>(start);
                const Entity player = level.AddPlayer({0, 0, from});
                Physics physics(level.world, ReadMesh);
                level.Walk(physics, player, {}, 0.1f, fps);
                const int frames = static_cast<int>(3.5f / speed * fps);
                float top = 0.0f;
                for (int i = 0; i < frames; ++i) {
                    level.Walk(physics, player, {0, 0, -speed}, 1.0f / fps, fps);
                    top = std::max(top, level.PlaceOf(player).y);
                    highestHop = std::max(highestHop, top - level.PlaceOf(player).y);
                }
                CHECK(level.PlaceOf(player).y == doctest::Approx(1.5f).epsilon(0.02));
                const float walked = from - level.PlaceOf(player).z;
                mostLost = std::max(mostLost, static_cast<float>(frames) / fps - walked / speed);
            }
            CHECK(mostLost < 0.06f);
            CHECK(highestHop < 0.12f);
        }
    }
}

TEST_CASE("slopes can be walked on unless they are too steep") {
    Level level;
    level.AddBox("Hill", {0, 0, -5}, {4, 0.2f, 12}, {30, 0, 0});
    level.AddBox("Cliff", {20, 0, -5}, {4, 0.2f, 12}, {65, 0, 0});
    const Entity player = level.AddPlayer({0, 0, 3});
    Physics physics(level.world);
    level.Walk(physics, player, {0, 0, -3}, 4.0f);
    const Vec3 onHill = level.PlaceOf(player);
    CHECK(onHill.y > 0.5f);
    CHECK(level.Body(player).onGround);
    level.Walk(physics, player, {}, 3.0f);
    CHECK(Length(level.PlaceOf(player) - onHill) < 0.03f); // does not slide down

    level.world.Get<Transform>(player).position = {20, 0, 0};
    level.Walk(physics, player, {0, 0, -3}, 3.0f);
    CHECK(level.PlaceOf(player).y < 0.4f);
}

TEST_CASE("a character jumps, and a ceiling stops it") {
    Level level;
    const Entity player = level.AddPlayer({0, 0, 0});
    Physics physics(level.world);
    const auto jump = [&] {
        Wait(physics, 1.0f);
        REQUIRE(level.Body(player).onGround);
        level.Body(player).velocity.y = 5.0f;
        float highest = 0.0f;
        int frames = 0;
        do {
            physics.Update(1.0f / 60.0f);
            highest = std::max(highest, level.PlaceOf(player).y);
            ++frames;
        } while (!level.Body(player).onGround && frames < 300);
        CHECK(std::abs(level.PlaceOf(player).y) < 0.05f);
        return std::pair(highest, frames);
    };
    const auto [free, freeFrames] = jump();
    CHECK(free == doctest::Approx(1.27f).epsilon(0.05)); // 5 * 5 / (2 * 9.81)
    CHECK(freeFrames == doctest::Approx(61).epsilon(0.05));

    level.AddBox("Ceiling", {0, 2.6f, 0}, {4, 1, 4}); // 0.3 above the head
    const auto [low, lowFrames] = jump();
    CHECK(low < 0.31f);
    CHECK(lowFrames < 25); // it does not hang under the ceiling
}

TEST_CASE("a character crouches, and stands up only where there is room") {
    Level level;
    level.AddBox("Beam", {0, 1.75f, -3}, {4, 1, 2}); // leaves 1.25 above the floor
    const Entity player = level.AddPlayer({0, 0, 0});
    Physics physics(level.world);
    level.Walk(physics, player, {0, 0, -2}, 1.5f);
    CHECK(level.PlaceOf(player).z > -2.0f); // too tall

    level.Body(player).wantsToCrouch = true;
    level.Walk(physics, player, {0, 0, -2}, 0.8f);
    CHECK(level.Body(player).crouching);
    CHECK(level.PlaceOf(player).z == doctest::Approx(-3.3f).epsilon(0.1));

    level.Body(player).wantsToCrouch = false;
    level.Walk(physics, player, {}, 0.5f);
    CHECK(level.Body(player).crouching); // the beam is in the way
    level.Walk(physics, player, {0, 0, -2}, 1.5f);
    CHECK_FALSE(level.Body(player).crouching);
    CHECK(level.PlaceOf(player).z < -4.2f);
    CHECK(std::abs(level.PlaceOf(player).y) < 0.05f);
}

TEST_CASE("a ray finds the nearest thing") {
    Level level;
    const Entity near = level.AddBox("Near", {0, 1, -5}, {1, 1, 1});
    const Entity far = level.AddBox("Far", {0, 1, -9}, {1, 1, 1});
    const Entity zone = level.AddBox("Zone", {0, 1, -2}, {1, 1, 1});
    level.world.Get<Collider>(zone).trigger = true;
    const Entity player = level.AddPlayer({0, 0, 3});
    Physics physics(level.world);

    const RayHit hit = physics.Raycast({0, 1, 0}, {0, 0, -20}, 50.0f);
    CHECK(hit);
    CHECK(hit.entity == near); // through the trigger
    CHECK(hit.distance == doctest::Approx(4.5f));
    CHECK(hit.position.z == doctest::Approx(-4.5f));
    CHECK(hit.normal.z == doctest::Approx(1.0f));
    CHECK(physics.Raycast({0, 1, 0}, {0, 0, -1}, 50.0f, near).entity == far);
    CHECK_FALSE(physics.Raycast({0, 1, 0}, {0, 0, -1}, 4.0f));
    CHECK_FALSE(physics.Raycast({0, 1, 0}, {}, 4.0f));
    CHECK_FALSE(physics.Raycast({0, 1, 0}, {0, 1, 0}, 100.0f));

    // Characters are hit too, except by themselves.
    CHECK(physics.Raycast({0, 1, 0}, {0, 0, 1}, 50.0f).entity == player);
    const Entity eyes = level.world.CreateEntity("Eyes", player);
    CHECK(physics.Raycast({0, 1.6f, 3}, {0, 0, -1}, 50.0f, player).entity == kNoEntity);
    CHECK(physics.Raycast({0, 1, 3}, {0, 0, -1}, 50.0f, player).entity == near);
    CHECK(physics.Raycast({0, 1, 9}, {0, 0, -1}, 50.0f, eyes).entity == player);
}

TEST_CASE("doors push a character, and lifts carry it") {
    Level level;
    const Entity door = level.AddBox("Door", {0, 0, 0}, {});
    level.world.Get<Collider>(door) = {
        .shape = Shape::Box, .center = {0.75f, 1.0f, 0}, .size = {1.5f, 2, 0.1f}};
    const Entity player = level.AddPlayer({0.8f, 0, 0.6f});
    const Entity lift = level.AddBox("Lift", {10, 0, 0}, {2, 0.2f, 2});
    const Entity rider = level.AddPlayer({10, 0.1f, 0});
    Physics physics(level.world);
    Wait(physics, 0.5f);
    for (int i = 0; i < 60; ++i) {
        level.world.Get<Transform>(door).rotation.y -= 1.5f; // opens towards the player
        level.world.Get<Transform>(lift).position.y += 2.0f / 60.0f;
        level.world.Get<Transform>(lift).position.x += 1.0f / 60.0f;
        physics.Update(1.0f / 60.0f);
    }
    // The door is at 90 degrees now, and the player was pushed out of its way.
    CHECK(level.PlaceOf(player).x < -0.2f);
    CHECK(level.PlaceOf(rider).y == doctest::Approx(2.1f).epsilon(0.03));
    CHECK(level.PlaceOf(rider).x == doctest::Approx(11.0f).epsilon(0.01));
    CHECK(level.Body(rider).onGround);
    CHECK(Length(level.Body(rider).velocity) < 0.1f); // it only stands there

    const Vec3 end = level.PlaceOf(player);
    Wait(physics, 1.0f);
    CHECK(Length(level.PlaceOf(player) - end) < 0.05f); // the door stands still again
    CHECK(level.PlaceOf(rider).y == doctest::Approx(2.1f).epsilon(0.03));
}

TEST_CASE("a character pushes light things and stands on them") {
    Level level;
    const Entity crate = level.AddCrate("Crate", {0, 0.5f, -1.5f});
    level.world.Get<RigidBody>(crate).mass = 5.0f;
    const Entity heavy = level.AddCrate("Safe", {5, 0.5f, -1.5f});
    level.world.Get<RigidBody>(heavy).mass = 2000.0f;
    const Entity player = level.AddPlayer({0, 0, 0});
    const Entity other = level.AddPlayer({5, 0, 0});
    const Entity rider = level.AddPlayer({5, 1.2f, -1.5f});
    Physics physics(level.world);
    level.Walk(physics, player, {0, 0, -1.5f}, 2.0f);
    CHECK(level.PlaceOf(crate).z < -2.0f);
    level.Walk(physics, other, {0, 0, -1.5f}, 2.0f);
    CHECK(level.PlaceOf(heavy).z == doctest::Approx(-1.5f).epsilon(0.02));
    CHECK(level.Body(rider).onGround);
    CHECK(level.PlaceOf(rider).y == doctest::Approx(1.0f).epsilon(0.05));
}

TEST_CASE("triggers notice characters and rigid bodies, once each") {
    Level level;
    const Entity zone = level.AddBox("Zone", {0, 1, 0}, {2, 2, 2});
    level.world.Get<Collider>(zone).trigger = true;
    const Entity crate = level.AddCrate("Crate", {0, 5, 0});
    const Entity player = level.AddPlayer({-3, 0, 0.8f});
    // A zone that a character carries does not see that character.
    const Entity sight = level.world.CreateEntity("Sight", player);
    level.world.Add(sight, Collider{.shape = Shape::Sphere, .size = {1, 1, 1}, .trigger = true});
    Physics physics(level.world);

    std::vector<TriggerEvent> events;
    const auto run = [&](Vec3 velocity, int frames) {
        events.clear();
        for (int i = 0; i < frames; ++i) {
            level.Body(player).velocity.x = velocity.x;
            for (const TriggerEvent& event : physics.Update(1.0f / 60.0f)) {
                events.push_back(event);
            }
        }
    };
    run({}, 120);
    REQUIRE(events.size() == 1);
    CHECK(events[0].trigger == zone);
    CHECK(events[0].other == crate);
    CHECK(events[0].entered);

    level.world.DestroyEntity(crate);
    run({}, 1);
    REQUIRE(events.size() == 1);
    CHECK_FALSE(events[0].entered);
    CHECK_FALSE(level.world.IsValid(events[0].other));

    run({3, 0, 0}, 120);
    REQUIRE(events.size() == 2);
    CHECK(events[0].other == player);
    CHECK(events[0].entered);
    CHECK(events[1].other == player);
    CHECK_FALSE(events[1].entered);
}

TEST_CASE("a rigid body is made of all colliders below it") {
    Level level;
    const Entity table = level.world.CreateEntity("Table");
    level.world.Get<Transform>(table) = {.position = {0, 3, 0}, .rotation = {0, 40, 0}};
    level.world.Add<RigidBody>(table);
    const Entity top = level.world.CreateEntity("Top", table);
    level.world.Get<Transform>(top) = {.position = {0, 1, 0}, .scale = {2, 0.1f, 2}};
    level.world.Add(top, Collider{.shape = Shape::Box});
    for (const float x : {-0.9f, 0.9f}) {
        for (const float z : {-0.9f, 0.9f}) {
            const Entity leg = level.world.CreateEntity("Leg", table);
            level.world.Get<Transform>(leg).position = {x, 0.5f, z};
            level.world.Add(leg, Collider{.shape = Shape::Box, .size = {0.1f, 1, 0.1f}});
        }
    }
    Physics physics(level.world);
    Wait(physics, 3.0f);
    CHECK(std::abs(level.PlaceOf(table).y) < 0.05f); // stands on its legs
    CHECK(level.PlaceOf(top).y == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(level.world.Get<Transform>(top).position == Vec3{0, 1, 0}); // moves with the table
    CHECK(physics.Raycast({0, 5, 0}, {0, -1, 0}, 10.0f).entity == table);

    // Without its legs, it lies on the floor.
    while (level.world.Children(table).size() > 1) {
        level.world.DestroyEntity(level.world.Children(table).back());
    }
    Wait(physics, 2.0f);
    CHECK(level.PlaceOf(top).y == doctest::Approx(0.05f).epsilon(0.5));
}

TEST_CASE("pushing moves a rigid body, also below a turned and stretched parent") {
    Level level;
    const Entity group = level.world.CreateEntity("Group");
    level.world.Get<Transform>(group) = {
        .position = {0, 0, 5}, .rotation = {0, 90, 0}, .scale = {2, 2, 2}};
    const Entity crate = level.world.CreateEntity("Crate", group);
    level.world.Get<Transform>(crate) = {.position = {0, 0.25f, 0}, .scale = {-0.5f, 0.5f, 0.5f}};
    level.world.Add(crate, Collider{.shape = Shape::Box});
    level.world.Add(crate, RigidBody{.mass = 4.0f});
    const Entity label = level.world.CreateEntity("Label", crate);
    Physics physics(level.world);
    Wait(physics, 0.5f);
    const Vec3 start = level.PlaceOf(crate);
    CHECK(start.y == doctest::Approx(0.5f).epsilon(0.05));
    physics.Push(label, {0, 12, 0}); // 3 units per second, straight up
    physics.Update(1.0f / 60.0f);
    CHECK(level.PlaceOf(crate).y - start.y == doctest::Approx(3.0f / 60.0f).epsilon(0.1));
    CHECK(level.world.Get<Transform>(crate).scale == Vec3{-0.5f, 0.5f, 0.5f});
    Wait(physics, 2.0f);
    CHECK(Length(level.PlaceOf(crate) - start) < 0.1f);

    // A push at the side makes it turn. One on a wall does nothing.
    physics.Push(crate, {0, 0, -20}, level.PlaceOf(crate) + Vec3{0.5f, 0, 0});
    physics.Push(level.floor, {0, 100, 0});
    physics.Push(kNoEntity, {0, 100, 0});
    Wait(physics, 0.2f);
    CHECK(level.PlaceOf(crate).z < start.z - 0.1f);
    CHECK(std::abs(level.world.Get<Transform>(crate).rotation.y) > 1.0f);

    // Something that was made just now can be thrown at once.
    const Entity ball = level.AddCrate("Ball", {20, 5, 0});
    physics.Push(ball, {0, 0, -100});
    physics.Update(1.0f / 60.0f);
    CHECK(level.PlaceOf(ball).z < -0.1f);
}

TEST_CASE("components can change while the game runs") {
    Level level;
    const Entity crate = level.AddCrate("Crate", {0, 0.5f, 0});
    const Entity player = level.AddPlayer({3, 0, 0});
    Physics physics(level.world);
    Wait(physics, 0.5f);

    level.world.Remove<RigidBody>(crate); // is now a wall
    level.world.Get<Transform>(crate).position.y = 4.0f;
    Wait(physics, 1.0f);
    CHECK(level.PlaceOf(crate).y == 4.0f);
    level.world.Add<RigidBody>(crate);
    Wait(physics, 2.0f);
    CHECK(level.PlaceOf(crate).y == doctest::Approx(0.5f).epsilon(0.05));
    level.world.Get<Transform>(crate).position = {0, 8, 0}; // put somewhere else
    physics.Update(1.0f / 60.0f);
    CHECK(level.PlaceOf(crate).y == doctest::Approx(8.0f).epsilon(0.01));
    level.world.Get<Collider>(crate).size = {1, 3, 1};
    Wait(physics, 3.0f);
    CHECK(level.PlaceOf(crate).y == doctest::Approx(1.5f).epsilon(0.05));
    level.world.Remove<Collider>(crate);
    {
        const LogCatcher log;
        Wait(physics, 0.1f);
        REQUIRE(log.lines.size() == 1); // says it once
        CHECK(log.lines[0].find("Crate") != std::string::npos);
    }
    CHECK_FALSE(physics.Raycast({0, 1.5f, 5}, {0, 0, -1}, 10.0f));

    level.Body(player).height = 3.0f;
    physics.Update(1.0f / 60.0f);
    CHECK(physics.Raycast({3, 2.5f, 5}, {0, 0, -1}, 10.0f).entity == player);
    level.world.Remove<CharacterController>(player);
    physics.Update(1.0f / 60.0f);
    CHECK_FALSE(physics.Raycast({3, 1.0f, 5}, {0, 0, -1}, 10.0f));
    level.world.Clear();
    CHECK(physics.Update(1.0f / 60.0f).empty());
    CHECK_FALSE(physics.Raycast({0, 5, 0}, {0, -1, 0}, 10.0f));
}

TEST_CASE("a mesh that was exported again gets its new shape") {
    World world;
    const Entity floor = world.CreateEntity("Floor");
    world.Add(floor, MeshRenderer{.mesh = CubeMesh()});
    world.Add<Collider>(floor);
    Physics physics(world, ReadMesh);
    const auto height = [&] { return physics.Raycast({0, 9, 0}, {0, -1, 0}, 20.0f).position.y; };
    CHECK(height() == doctest::Approx(0.5f));
    MeshData taller;
    AddBox(taller, {}, {1, 4, 1}, 1.0f, 1.0f);
    meshes[Asset("test/cube")] = taller;
    physics.ReloadMeshes();
    physics.Update(1.0f / 60.0f);
    CHECK(height() == doctest::Approx(2.0f));
}

TEST_CASE("colliders without a usable shape do no harm") {
    const LogCatcher log;
    Level level;
    const Entity empty = level.world.CreateEntity("Empty");
    level.world.Add<Collider>(empty); // follows a mesh that is not there
    const Entity missing = level.world.CreateEntity("Missing");
    level.world.Add(missing, MeshRenderer{.mesh = Asset("test/missing")});
    level.world.Add<Collider>(missing);
    const Entity flat = level.AddCrate("Flat", {0, 2, 0});
    level.world.Get<Transform>(flat).scale = {0, 0, 0};
    const Entity paper = level.world.CreateEntity("Paper");
    level.world.Get<Transform>(paper).position = {3, 2, 0};
    level.world.Add(paper, MeshRenderer{.mesh = FloorMesh()});
    level.world.Add<Collider>(paper);
    level.world.Add<RigidBody>(paper);
    // More corners than Jolt accepts for a closed shape.
    MeshData ball;
    AddSphere(ball, {}, 0.5f, 60, 40);
    meshes[Asset("test/ball")] = ball;
    const Entity round = level.world.CreateEntity("Round");
    level.world.Get<Transform>(round).position = {20, 2, 0};
    level.world.Add(round, MeshRenderer{.mesh = Asset("test/ball")});
    level.world.Add<Collider>(round);
    level.world.Add<RigidBody>(round);

    Physics physics(level.world, ReadMesh);
    Wait(physics, 2.0f);
    REQUIRE(log.lines.size() == 1);
    CHECK(log.lines[0].find("Empty") != std::string::npos);
    CHECK(std::abs(level.PlaceOf(paper).y) < 0.05f);
    CHECK(level.PlaceOf(round).y == doctest::Approx(0.5f).epsilon(0.1));
}
