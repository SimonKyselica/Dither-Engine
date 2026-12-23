#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/math.h"
#include "engine/world.h"

namespace engine {

// What a ray found.
struct RayHit {
    Entity entity = kNoEntity; // kNoEntity when there was nothing
    Vec3 position;
    Vec3 normal; // the direction the surface faces, towards where the ray came from
    float distance = 0.0f;

    // Allows: if (const RayHit hit = physics().Raycast(...))
    explicit operator bool() const { return entity != kNoEntity; }
};

// Somebody went into a trigger, or left it. Only characters and rigid bodies count.
struct TriggerEvent {
    Entity trigger = kNoEntity;
    Entity other = kNoEntity; // may be gone already when it left
    bool entered = false;
};

// Moves everything with a RigidBody or a CharacterController, and lets it collide
// with everything that has a Collider. It exists only while the game is being played.
//
// The components are all you need to work with: add, change or remove them, or move
// an object with its Transform, and the physics follows on the next Update.
//
// No type of the Jolt library appears in this header. Only the engine's physics
// folder knows about it, just as only the render folder knows about raylib.
class Physics {
public:
    // Gives the three corners of every triangle of a mesh, one after the other.
    using MeshReader = std::function<std::vector<Vec3>(AssetId mesh)>;

    // The world must stay alive for as long as this.
    ENGINE_API explicit Physics(World& world, MeshReader readMesh = nullptr);
    ENGINE_API ~Physics();
    Physics(const Physics&) = delete;
    Physics& operator=(const Physics&) = delete;

    // --- For game code.

    // Finds the first solid thing on a straight line. Rays go through triggers.
    // `ignore` is an entity that the ray also goes through, with everything below
    // it. Usually that is whoever is looking or shooting.
    ENGINE_API RayHit Raycast(Vec3 from, Vec3 direction, float distance,
                              Entity ignore = kNoEntity) const;

    // Gives a RigidBody a sudden push. A strength of 10 makes something of 10
    // kilograms 1 unit per second faster. Pushing a point other than the middle also
    // makes it turn. For an entity below a RigidBody, that body is pushed.
    ENGINE_API void Push(Entity entity, Vec3 strength, std::optional<Vec3> at = std::nullopt);

    // --- For the program that runs the game.

    // Moves the world forward and says what happened at the triggers. Call this once
    // per frame.
    ENGINE_API std::vector<TriggerEvent> Update(float dt);

    // Reads all meshes again, after a model file has changed.
    ENGINE_API void ReloadMeshes();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
