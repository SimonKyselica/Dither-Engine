#include "engine/physics.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>

#include "physics/jolt.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include "physics/shapes.h"

#include "engine/log.h"

namespace engine {
namespace {

constexpr float kGravity = 9.81f;
constexpr float kFriction = 0.5f;
// Jolt is made for steps of this length. Longer frames are cut into several.
constexpr float kLongestStep = 1.0f / 60.0f;
constexpr int kMostSteps = 8;
// A solid object that moves further than this within one frame was put somewhere
// else. It must not sweep away everything in between.
constexpr float kFarthestMove = 1.0f;

constexpr JPH::uint kMostBodies = 16384;
constexpr JPH::uint kMostPairs = 16384;
constexpr JPH::uint kMostContacts = 8192;
constexpr JPH::uint kTemporaryMemory = 16 * 1024 * 1024;

// --- What collides with what --------------------------------------------------

// Solid objects never have to be checked against each other.
constexpr JPH::ObjectLayer kSolidLayer = 0;
constexpr JPH::ObjectLayer kMovingLayer = 1; // rigid bodies and characters

class LayerPairs final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return a == kMovingLayer || b == kMovingLayer;
    }
};

// Jolt searches faster when still and moving things are kept apart.
class LayerTrees final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
    }
};

class LayerWithTree final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
        return a == kMovingLayer || b == JPH::BroadPhaseLayer(kMovingLayer);
    }
};

// --- Starting Jolt ------------------------------------------------------------

void ForwardMessage(const char* format, ...) {
    char text[1024];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    LogWarning(std::string("Physics: ") + text);
}

#if defined(JPH_ENABLE_ASSERTS)
// Debug builds of Jolt check themselves. Normally a failed check stops the program,
// but that would close the editor.
bool ForwardFailedCheck(const char* check, const char* message, const char* file, JPH::uint line) {
    LogError("Physics: " + std::string(message ? message : check) + " (" + file + ":" +
             std::to_string(line) + ")");
    return false;
}
#endif

void StartJolt() {
    static const bool started = [] {
        JPH::RegisterDefaultAllocator();
        JPH::Trace = ForwardMessage;
#if defined(JPH_ENABLE_ASSERTS)
        JPH::AssertFailed = ForwardFailedCheck;
#endif
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
        return true;
    }();
    static_cast<void>(started);
}

// Every body in Jolt remembers its entity as a number.
JPH::uint64 ToNumber(Entity entity) {
    return static_cast<JPH::uint64>(entt::to_integral(entity));
}
Entity ToEntity(JPH::uint64 number) {
    return static_cast<Entity>(static_cast<std::uint32_t>(number));
}

// --- What physics remembers about the world -----------------------------------

// A Collider without a RigidBody: a wall, or a door that a script moves.
struct Solid {
    JPH::BodyID body; // invalid when it has no shape
    Collider collider;
    AssetId mesh = AssetId::None;
    Matrix4 placement; // in the world, during the last update
    Matrix4 stretch;   // what the shape was made for
    bool moving = false;
    bool outdated = false;
};

// A RigidBody with all its Colliders.
struct Falling {
    struct Part {
        Entity entity = kNoEntity;
        Collider collider;
        AssetId mesh = AssetId::None;
        Matrix4 placement; // as seen from the body
    };
    JPH::BodyID body;
    RigidBody settings;
    std::vector<Part> parts;
    Matrix4 placement;
    Matrix4 stretch;
    bool outdated = false;
};

struct Walker {
    JPH::Ref<JPH::CharacterVirtual> body;
    CharacterController settings;
    // The inner shapes are what rays and rigid bodies hit. They are a little
    // thinner, so that the character itself notices everything first.
    ShapeRef standing, standingInner;
    ShapeRef crouched, crouchedInner;
    Vec3 position; // in the world, after the last update
};

struct Trigger {
    ShapeRef shape;
    Collider collider;
    AssetId mesh = AssetId::None;
    Matrix4 stretch;
    std::set<Entity> inside;
    bool outdated = false;
};

bool SameParts(const std::vector<Falling::Part>& a, const std::vector<Falling::Part>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& p, const auto& q) {
        return p.entity == q.entity && p.collider == q.collider && p.mesh == q.mesh &&
               NearlyEqual(p.placement, q.placement);
    });
}

bool SameSettings(const CharacterController& a, const CharacterController& b) {
    return a.height == b.height && a.crouchHeight == b.crouchHeight && a.radius == b.radius &&
           a.stepHeight == b.stepHeight && a.steepestSlope == b.steepestSlope;
}

// How fast a character must go up, or down, to follow the ground at full speed.
// Without this, slopes and the edges of steps would slow it down.
float ClimbingSpeed(const JPH::CharacterVirtual& body, JPH::Vec3 velocity) {
    std::optional<float> speed;
    for (const JPH::CharacterContact& contact : body.GetActiveContacts()) {
        // At the edge of a step the surface is flat, but the round bottom of the
        // character touches it at an angle. That angle holds it back.
        const JPH::Vec3 normal = contact.mContactNormal;
        if (contact.mHadCollision && !contact.mWasDiscarded && !body.IsSlopeTooSteep(normal) &&
            !body.IsSlopeTooSteep(contact.mSurfaceNormal)) {
            const float needed = -velocity.Dot(normal) / normal.GetY();
            speed = std::max(speed.value_or(needed), needed);
        }
    }
    return speed.value_or(0.0f);
}

// How high the step is that a character bumps into, or 0. Jolt climbs steps by
// itself, but it does not recognise all edges of a mesh. This can also be the foot of
// a steep slope, so look afterwards whether there is ground to stand on.
float StepInTheWay(const JPH::CharacterVirtual& body, JPH::Vec3 velocity, float stepHeight) {
    float highest = 0.0f;
    for (const JPH::CharacterContact& contact : body.GetActiveContacts()) {
        const JPH::Vec3 normal = contact.mContactNormal;
        const auto height =
            static_cast<float>(contact.mPosition.GetY() - body.GetPosition().GetY());
        if (contact.mHadCollision && !contact.mWasDiscarded && velocity.Dot(normal) < 0.0f &&
            body.IsSlopeTooSteep(normal) && normal.GetY() > 0.05f && height <= stepHeight) {
            highest = std::max(highest, height);
        }
    }
    return highest;
}

} // namespace

struct Physics::Impl {
    Impl(World& w, MeshReader readMesh);
    ~Impl();

    void Sync(float dt);
    void SyncSolid(Entity entity, const Collider& collider, float dt);
    void SyncTrigger(Entity entity, const Collider& collider);
    void SyncFalling(Entity entity, const RigidBody& settings);
    void SyncWalker(Entity entity, const CharacterController& settings);
    template <typename Record, typename IsWanted>
    void Forget(std::unordered_map<Entity, Record>& records, IsWanted isWanted);
    void Remove(JPH::BodyID& body);
    void WakeAround(const JPH::BodyID& body);
    void Remove(Walker& walker) { walker.body = nullptr; }
    void Remove(Solid& solid) { Remove(solid.body); }
    void Remove(Falling& record) { Remove(record.body); }

    void Walk(Entity entity, CharacterController& controller, Walker& walker, float dt);
    void WriteBack(Entity entity, Falling& falling);
    std::vector<TriggerEvent> FindVisitors();

    Entity OwnerOf(Entity entity);
    void CollectParts(Entity entity, const Pose& pose, bool isTop,
                      std::vector<Falling::Part>& parts);
    bool IsWithin(Entity entity, Entity ancestor) const;
    AssetId MeshOf(Entity entity);
    void Warn(Entity entity, const std::string& text);

    World& world;
    ShapeMaker shapes;

    LayerPairs layerPairs;
    LayerTrees layerTrees;
    LayerWithTree layerWithTree;
    JPH::TempAllocatorImplWithMallocFallback memory{kTemporaryMemory};
    // Everything runs in the main thread. A small game needs no more, and it keeps
    // surprises away.
    JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
    JPH::PhysicsSystem system;

    std::unordered_map<Entity, Solid> solids;
    std::unordered_map<Entity, Falling> falling;
    std::unordered_map<Entity, Walker> walkers;
    std::unordered_map<Entity, Trigger> triggers;
};

Physics::Impl::Impl(World& w, MeshReader readMesh) : world(w), shapes(std::move(readMesh)) {
    system.Init(kMostBodies, 0, kMostPairs, kMostContacts, layerTrees, layerWithTree, layerPairs);
    system.SetGravity(JPH::Vec3(0.0f, -kGravity, 0.0f));
    // Models are often drawn from both sides, so things must not fall through a
    // floor that was modelled upside down.
    system.SetSimCollideBodyVsBody(
        [](const JPH::Body& body1, const JPH::Body& body2, JPH::Mat44Arg center1,
           JPH::Mat44Arg center2, JPH::CollideShapeSettings& settings,
           JPH::CollideShapeCollector& collector, const JPH::ShapeFilter& filter) {
            settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
            JPH::PhysicsSystem::sDefaultSimCollideBodyVsBody(body1, body2, center1, center2,
                                                             settings, collector, filter);
        });
}

Physics::Impl::~Impl() {
    walkers.clear(); // these remove their own bodies
    for (auto& [entity, solid] : solids) {
        Remove(solid);
    }
    for (auto& [entity, body] : falling) {
        Remove(body);
    }
}

void Physics::Impl::Remove(JPH::BodyID& body) {
    if (!body.IsInvalid()) {
        WakeAround(body);
        system.GetBodyInterface().RemoveBody(body);
        system.GetBodyInterface().DestroyBody(body);
        body = {};
    }
}

// Bodies at rest are asleep. What stands on this one has to fall when it goes away.
void Physics::Impl::WakeAround(const JPH::BodyID& body) {
    JPH::BodyInterface& bodies = system.GetBodyInterface();
    JPH::AABox around = bodies.GetTransformedShape(body).GetWorldSpaceBounds();
    around.ExpandBy(JPH::Vec3::sReplicate(0.1f));
    bodies.ActivateBodiesInAABox(around, {}, {});
}

void Physics::Impl::Warn(Entity entity, const std::string& text) {
    LogWarning(world.Get<Name>(entity).value + ": " + text);
}

AssetId Physics::Impl::MeshOf(Entity entity) {
    const auto* object = world.TryGet<MeshRenderer>(entity);
    return object ? object->mesh : AssetId::None;
}

bool Physics::Impl::IsWithin(Entity entity, Entity ancestor) const {
    if (ancestor == kNoEntity) {
        return false;
    }
    while (world.IsValid(entity)) {
        if (entity == ancestor) {
            return true;
        }
        entity = world.Parent(entity);
    }
    return false;
}

// The character or rigid body that a Collider belongs to, or kNoEntity.
Entity Physics::Impl::OwnerOf(Entity entity) {
    while (entity != kNoEntity && !world.TryGet<CharacterController>(entity) &&
           !world.TryGet<RigidBody>(entity)) {
        entity = world.Parent(entity);
    }
    return entity;
}

// --- Following the world --------------------------------------------------------
//
// Scripts and the Inspector may change any component at any time. So once per frame,
// everything is compared with what Jolt knows, and only the differences are passed on.

template <typename Record, typename IsWanted>
void Physics::Impl::Forget(std::unordered_map<Entity, Record>& records, IsWanted isWanted) {
    std::erase_if(records, [&](auto& item) {
        auto& [entity, record] = item;
        if (world.IsValid(entity) && isWanted(entity)) {
            return false;
        }
        if constexpr (!std::is_same_v<Record, Trigger>) {
            Remove(record);
        }
        return true;
    });
}

void Physics::Impl::Sync(float dt) {
    Forget(solids, [this](Entity entity) {
        const auto* collider = world.TryGet<Collider>(entity);
        return collider && !collider->trigger && OwnerOf(entity) == kNoEntity;
    });
    Forget(triggers, [this](Entity entity) {
        const auto* collider = world.TryGet<Collider>(entity);
        return collider && collider->trigger;
    });
    Forget(falling, [this](Entity entity) {
        return world.TryGet<RigidBody>(entity) && !world.TryGet<CharacterController>(entity);
    });
    Forget(walkers, [this](Entity entity) { return world.TryGet<CharacterController>(entity); });

    for (auto [entity, collider] : world.View<Collider>().each()) {
        if (collider.trigger) {
            SyncTrigger(entity, collider);
        } else if (OwnerOf(entity) == kNoEntity) {
            SyncSolid(entity, collider, dt);
        }
    }
    for (auto [entity, settings] : world.View<RigidBody>().each()) {
        if (!world.TryGet<CharacterController>(entity)) {
            SyncFalling(entity, settings);
        }
    }
    for (auto [entity, settings] : world.View<CharacterController>().each()) {
        SyncWalker(entity, settings);
    }
}

void Physics::Impl::SyncSolid(Entity entity, const Collider& collider, float dt) {
    const Matrix4 placement = world.WorldMatrix(entity);
    const AssetId mesh = MeshOf(entity);
    const auto [found, isNew] = solids.try_emplace(entity);
    Solid& solid = found->second;
    const bool sameShape =
        !isNew && !solid.outdated && solid.collider == collider && solid.mesh == mesh;
    if (sameShape && solid.placement == placement && !solid.moving) {
        return; // true for nearly everything, nearly always
    }

    JPH::BodyInterface& bodies = system.GetBodyInterface();
    const Pose pose = PoseOf(placement);
    const Matrix4 stretch = RelativeTo(pose, placement);
    if (sameShape && NearlyEqual(solid.stretch, stretch)) {
        if (!solid.body.IsInvalid()) {
            const bool moved = solid.placement != placement;
            const bool far =
                Length(placement.origin - solid.placement.origin) > kFarthestMove || dt <= 0.0f;
            if (moved && far) {
                WakeAround(solid.body);
                bodies.SetPositionRotationAndVelocity(solid.body, pose.position, pose.rotation,
                                                      JPH::Vec3::sZero(), JPH::Vec3::sZero());
            } else {
                // With this, Jolt knows its speed, so it pushes and carries things. When
                // it stands still again, this once sets the speed back to zero.
                bodies.SetMotionType(solid.body, JPH::EMotionType::Kinematic,
                                     JPH::EActivation::Activate);
                bodies.MoveKinematic(solid.body, pose.position, pose.rotation, dt);
            }
            solid.moving = moved && !far;
        }
        solid.placement = placement;
        return;
    }

    Remove(solid);
    solid = {.body = {},
             .collider = collider,
             .mesh = mesh,
             .placement = placement,
             .stretch = stretch,
             .moving = false,
             .outdated = false};
    const ShapeRef shape = shapes.Make(collider, mesh, stretch, false);
    if (!shape) {
        if (mesh == AssetId::None) {
            Warn(entity, "its Collider follows the mesh, but there is none. Choose another shape.");
        }
        return;
    }
    JPH::BodyCreationSettings settings(shape, pose.position, pose.rotation,
                                       JPH::EMotionType::Static, kSolidLayer);
    settings.mAllowDynamicOrKinematic = true; // a script may move it later
    // Nothing can push it, so its weight does not matter. Jolt wants to know anyway.
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
    settings.mMassPropertiesOverride.mMass = 1.0f;
    settings.mMassPropertiesOverride.mInertia = JPH::Mat44::sIdentity();
    settings.mFriction = kFriction;
    settings.mUserData = ToNumber(entity);
    solid.body = bodies.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
}

void Physics::Impl::SyncTrigger(Entity entity, const Collider& collider) {
    const Matrix4 placement = world.WorldMatrix(entity);
    const Matrix4 stretch = RelativeTo(PoseOf(placement), placement);
    const AssetId mesh = MeshOf(entity);
    const auto [found, isNew] = triggers.try_emplace(entity);
    Trigger& trigger = found->second;
    if (!isNew && !trigger.outdated && trigger.collider == collider && trigger.mesh == mesh &&
        NearlyEqual(trigger.stretch, stretch)) {
        return;
    }
    // Whoever is inside stays there. FindVisitors sees whether that is still true.
    trigger.collider = collider;
    trigger.mesh = mesh;
    trigger.stretch = stretch;
    trigger.outdated = false;
    trigger.shape = shapes.Make(collider, mesh, stretch, true);
    if (!trigger.shape && mesh == AssetId::None) {
        Warn(entity, "its Collider follows the mesh, but there is none. Choose another shape.");
    }
}

void Physics::Impl::CollectParts(Entity entity, const Pose& pose, bool isTop,
                                 std::vector<Falling::Part>& parts) {
    if (!isTop && OwnerOf(entity) == entity) {
        return; // a body of its own
    }
    if (const auto* collider = world.TryGet<Collider>(entity); collider && !collider->trigger) {
        parts.push_back({entity, *collider, MeshOf(entity),
                         RelativeTo(pose, world.WorldMatrix(entity))});
    }
    for (const Entity child : world.Children(entity)) {
        CollectParts(child, pose, false, parts);
    }
}

void Physics::Impl::SyncFalling(Entity entity, const RigidBody& settings) {
    const Matrix4 placement = world.WorldMatrix(entity);
    const Pose pose = PoseOf(placement);
    std::vector<Falling::Part> parts;
    CollectParts(entity, pose, true, parts);
    const auto [found, isNew] = falling.try_emplace(entity);
    Falling& record = found->second;
    JPH::BodyInterface& bodies = system.GetBodyInterface();
    if (!isNew && !record.outdated && record.settings == settings &&
        SameParts(record.parts, parts)) {
        if (record.placement != placement && !record.body.IsInvalid()) {
            // A script put it somewhere else.
            bodies.SetPositionAndRotation(record.body, pose.position, pose.rotation,
                                          JPH::EActivation::Activate);
        }
        record.placement = placement;
        return;
    }

    // Make it again, but let it move on as before.
    JPH::Vec3 speed = JPH::Vec3::sZero();
    JPH::Vec3 spin = JPH::Vec3::sZero();
    if (!record.body.IsInvalid()) {
        bodies.GetLinearAndAngularVelocity(record.body, speed, spin);
        Remove(record);
    }
    record = {.body = {},
              .settings = settings,
              .parts = std::move(parts),
              .placement = placement,
              .stretch = RelativeTo(pose, placement),
              .outdated = false};
    JPH::StaticCompoundShapeSettings all;
    all.SetEmbedded();
    ShapeRef shape;
    for (const Falling::Part& part : record.parts) {
        if (const ShapeRef one = shapes.Make(part.collider, part.mesh, part.placement, true)) {
            all.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), one);
            shape = one;
        }
    }
    if (all.mSubShapes.size() > 1) {
        const auto result = all.Create();
        shape = result.IsValid() ? ShapeRef(result.Get()) : nullptr;
    }
    if (!shape) {
        Warn(entity, "it has a RigidBody but no Collider, so it cannot fall.");
        return;
    }
    JPH::BodyCreationSettings creation(shape, pose.position, pose.rotation,
                                       JPH::EMotionType::Dynamic, kMovingLayer);
    creation.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    creation.mMassPropertiesOverride.mMass = std::max(settings.mass, 0.01f);
    // Checks the whole way, so that small and fast things do not skip a thin wall.
    creation.mMotionQuality = JPH::EMotionQuality::LinearCast;
    creation.mFriction = kFriction;
    creation.mLinearVelocity = speed;
    creation.mAngularVelocity = spin;
    creation.mUserData = ToNumber(entity);
    record.body = bodies.CreateAndAddBody(creation, JPH::EActivation::Activate);
}

void Physics::Impl::SyncWalker(Entity entity, const CharacterController& settings) {
    const Vec3 position = world.WorldMatrix(entity).origin;
    const auto [found, isNew] = walkers.try_emplace(entity);
    Walker& walker = found->second;
    if (!isNew && SameSettings(walker.settings, settings)) {
        if (walker.position != position) {
            walker.body->SetPosition(ToJolt(position)); // a script put it somewhere else
            walker.position = position;
        }
        return;
    }
    constexpr float kInner = 0.9f;
    const float crouchHeight = std::min(settings.crouchHeight, settings.height);
    walker = {.body = nullptr,
              .settings = settings,
              .standing = StandingCapsule(settings.height, settings.radius),
              .standingInner = StandingCapsule(settings.height, settings.radius * kInner),
              .crouched = StandingCapsule(crouchHeight, settings.radius),
              .crouchedInner = StandingCapsule(crouchHeight, settings.radius * kInner),
              .position = position};
    JPH::CharacterVirtualSettings creation;
    creation.SetEmbedded();
    creation.mShape = settings.crouching ? walker.crouched : walker.standing;
    creation.mInnerBodyShape = settings.crouching ? walker.crouchedInner : walker.standingInner;
    creation.mInnerBodyLayer = kMovingLayer;
    creation.mMaxSlopeAngle = settings.steepestSlope * kDegreesToRadians;
    // Only what touches the round bottom can be stood on.
    creation.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -settings.radius);
    creation.mEnhancedInternalEdgeRemoval = true;
    walker.body = new JPH::CharacterVirtual(&creation, ToJolt(position), JPH::Quat::sIdentity(),
                                            ToNumber(entity), &system);
}

// --- Moving -----------------------------------------------------------------------

void Physics::Impl::Walk(Entity entity, CharacterController& controller, Walker& walker, float dt) {
    JPH::CharacterVirtual& body = *walker.body;
    const auto trees = system.GetDefaultBroadPhaseLayerFilter(kMovingLayer);
    const auto layers = system.GetDefaultLayerFilter(kMovingLayer);

    if (controller.wantsToCrouch != controller.crouching) {
        const bool crouch = controller.wantsToCrouch;
        // Standing up fails when something is in the way.
        const float allowedOverlap = crouch ? FLT_MAX : 1.5f * body.GetCharacterPadding();
        if (body.SetShape(crouch ? walker.crouched : walker.standing, allowedOverlap, trees, layers,
                          {}, {}, memory)) {
            body.SetInnerBodyShape(crouch ? walker.crouchedInner : walker.standingInner);
            controller.crouching = crouch;
        }
    }

    // On a lift, walking is relative to the lift.
    body.UpdateGroundVelocity();
    const bool jumps = controller.velocity.y > 0.1f;
    const bool stands = body.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    const JPH::Vec3 ground = stands ? body.GetGroundVelocity() : JPH::Vec3::sZero();
    JPH::Vec3 velocity = ToJolt(controller.velocity);
    if (!stands) {
        velocity.SetY(velocity.GetY() - kGravity * dt);
    } else if (!jumps) {
        velocity.SetY(0.0f); // otherwise it would slowly slide down every slope
    }
    const bool walks = stands && !jumps;
    const float climbing = walks ? ClimbingSpeed(body, velocity) : 0.0f;
    body.SetLinearVelocity(velocity + JPH::Vec3(0.0f, climbing, 0.0f) + ground);

    JPH::CharacterVirtual::ExtendedUpdateSettings settings;
    settings.mWalkStairsStepUp = JPH::Vec3(0.0f, controller.stepHeight, 0.0f);
    settings.mStickToFloorStepDown = JPH::Vec3(0.0f, -controller.stepHeight, 0.0f);
    const JPH::Vec3 before = body.GetPosition();
    body.ExtendedUpdate(dt, system.GetGravity(), settings, trees, layers, {}, {}, memory);
    const auto isOnGround = [&body] {
        return body.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    };
    if (walks && !isOnGround()) {
        // It climbed over an edge, and must not fly on.
        body.StickToFloor(settings.mStickToFloorStepDown, trees, layers, {}, {}, memory);
    }

    // Did something stop it? If that was a step, go the rest of the way over it.
    const float wayLength = velocity.Length() * dt; // walking has no height in it
    if (walks && wayLength > 0.0f) {
        const JPH::Vec3 direction = velocity / velocity.Length();
        const auto progress = [&] {
            return JPH::Vec3(body.GetPosition() - before - ground * dt).Dot(direction) / wayLength;
        };
        const float done = std::clamp(progress(), 0.0f, 1.0f);
        const float step = StepInTheWay(body, velocity, controller.stepHeight);
        if (done < 0.95f && step > 0.0f) {
            const JPH::Vec3 blocked = body.GetPosition();
            const float rest = dt * (1.0f - done);
            const auto move = [&](JPH::Vec3 speed) {
                body.SetLinearVelocity(speed);
                body.Update(rest, system.GetGravity(), trees, layers, {}, {}, memory);
            };
            move(JPH::Vec3(0.0f, (step + 0.01f) / rest, 0.0f));
            move(velocity);
            body.StickToFloor(settings.mStickToFloorStepDown, trees, layers, {}, {}, memory);
            if (!isOnGround() || progress() < done + 0.01f) {
                body.SetPosition(blocked);
                body.RefreshContacts(trees, layers, {}, {}, memory);
            }
        }
    }

    controller.onGround = isOnGround();
    // Walls, ceilings and steep slopes take away speed. Nothing here adds any: being
    // lifted by a step or pushed by a door ends at once.
    const auto rest = [](float wanted, float moved) {
        return std::clamp(moved, std::min(wanted, 0.0f), std::max(wanted, 0.0f));
    };
    const Vec3 wanted = FromJolt(velocity);
    const Vec3 moved = FromJolt((body.GetPosition() - before) / dt - ground);
    controller.velocity = {rest(wanted.x, moved.x),
                           controller.onGround ? 0.0f : rest(wanted.y, moved.y),
                           rest(wanted.z, moved.z)};

    Vec3 position = FromJolt(body.GetPosition());
    if (const Entity parent = world.Parent(entity); parent != kNoEntity) {
        if (const auto toParent = Inverse(world.WorldMatrix(parent))) {
            position = toParent->Point(position);
        }
    }
    world.Get<Transform>(entity).position = position;
    walker.position = world.WorldMatrix(entity).origin;
}

void Physics::Impl::WriteBack(Entity entity, Falling& record) {
    const JPH::BodyInterface& bodies = system.GetBodyInterface();
    if (record.body.IsInvalid() || !bodies.IsActive(record.body)) {
        return;
    }
    Pose pose;
    bodies.GetPositionAndRotation(record.body, pose.position, pose.rotation);
    Matrix4 local = ToMatrix(pose) * record.stretch;
    if (const Entity parent = world.Parent(entity); parent != kNoEntity) {
        if (const auto toParent = Inverse(world.WorldMatrix(parent))) {
            local = *toParent * local;
        }
    }
    Transform& transform = world.Get<Transform>(entity);
    // A mirrored object has axes that point backwards. That is part of its scale,
    // which stays as it is.
    const float signs[] = {transform.scale.x, transform.scale.y, transform.scale.z};
    for (int axis = 0; axis < 3; ++axis) {
        local.axes[axis] = local.axes[axis] * (signs[axis] < 0.0f ? -1.0f : 1.0f);
    }
    transform.position = local.origin;
    transform.rotation = RotationOf(local, transform.rotation);
    record.placement = world.WorldMatrix(entity);
}

std::vector<TriggerEvent> Physics::Impl::FindVisitors() {
    std::vector<TriggerEvent> events;
    const JPH::BodyInterface& bodies = system.GetBodyInterface();
    const JPH::SpecifiedObjectLayerFilter onlyMoving(kMovingLayer);
    for (auto& [entity, trigger] : triggers) {
        std::set<Entity> inside;
        if (trigger.shape) {
            const Pose pose = PoseOf(world.WorldMatrix(entity));
            JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> hits;
            system.GetNarrowPhaseQuery().CollideShape(
                trigger.shape, JPH::Vec3::sReplicate(1.0f),
                JPH::Mat44::sRotationTranslation(pose.rotation, pose.position)
                    .PreTranslated(trigger.shape->GetCenterOfMass()),
                {}, pose.position, hits, {}, onlyMoving);
            for (const JPH::CollideShapeResult& hit : hits.mHits) {
                const Entity other = ToEntity(bodies.GetUserData(hit.mBodyID2));
                // A monster does not walk into the trigger that it carries around.
                if (!IsWithin(entity, other)) {
                    inside.insert(other);
                }
            }
        }
        for (const Entity other : trigger.inside) {
            if (!inside.contains(other)) {
                events.push_back({entity, other, false});
            }
        }
        for (const Entity other : inside) {
            if (!trigger.inside.contains(other)) {
                events.push_back({entity, other, true});
            }
        }
        trigger.inside = std::move(inside);
    }
    return events;
}

// --- For everyone else --------------------------------------------------------------

Physics::Physics(World& world, MeshReader readMesh) {
    StartJolt();
    impl_ = std::make_unique<Impl>(world, std::move(readMesh));
    impl_->Sync(0.0f); // so that scripts can already look around in OnStart
    impl_->system.OptimizeBroadPhase();
}

Physics::~Physics() = default;

std::vector<TriggerEvent> Physics::Update(float dt) {
    impl_->Sync(dt);
    if (dt > 0.0f) {
        for (auto [entity, controller] : impl_->world.View<CharacterController>().each()) {
            impl_->Walk(entity, controller, impl_->walkers.at(entity), dt);
        }
        const int steps =
            std::clamp(static_cast<int>(std::ceil(dt / kLongestStep - 0.01f)), 1, kMostSteps);
        const JPH::EPhysicsUpdateError error =
            impl_->system.Update(dt, steps, &impl_->memory, &impl_->jobs);
        if (error != JPH::EPhysicsUpdateError::None) {
            LogWarning("Too many things touch each other at once, so some fall through.");
        }
        for (auto& [entity, record] : impl_->falling) {
            impl_->WriteBack(entity, record);
        }
    }
    return impl_->FindVisitors();
}

void Physics::ReloadMeshes() {
    impl_->shapes.ForgetMeshes();
    for (auto& [entity, solid] : impl_->solids) {
        solid.outdated = true;
    }
    for (auto& [entity, record] : impl_->falling) {
        record.outdated = true;
    }
    for (auto& [entity, trigger] : impl_->triggers) {
        trigger.outdated = true;
    }
}

RayHit Physics::Raycast(Vec3 from, Vec3 direction, float distance, Entity ignore) const {
    // Leaves out the entity that asks, which is usually at the start of the ray.
    class Others final : public JPH::BodyFilter {
    public:
        Others(const Impl& physics, Entity ignore) : physics_(physics), ignore_(ignore) {}
        bool ShouldCollideLocked(const JPH::Body& body) const override {
            return !physics_.IsWithin(ToEntity(body.GetUserData()), ignore_);
        }

    private:
        const Impl& physics_;
        Entity ignore_;
    };

    const Vec3 way = Normalize(direction);
    if (way == Vec3{} || distance <= 0.0f) {
        return {};
    }
    const JPH::RRayCast ray(ToJolt(from), ToJolt(way * distance));
    JPH::RayCastSettings settings;
    // Walls stop a ray from both sides. An object that the ray starts in does not.
    settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
    settings.mBackFaceModeConvex = JPH::EBackFaceMode::IgnoreBackFaces;
    settings.mTreatConvexAsSolid = false;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> found;
    impl_->system.GetNarrowPhaseQuery().CastRay(ray, settings, found, {}, {},
                                                Others(*impl_, ignore));
    if (!found.HadHit()) {
        return {};
    }

    RayHit hit;
    hit.distance = found.mHit.mFraction * distance;
    hit.position = from + way * hit.distance;
    const JPH::BodyLockRead lock(impl_->system.GetBodyLockInterface(), found.mHit.mBodyID);
    if (lock.Succeeded()) {
        const JPH::Body& body = lock.GetBody();
        hit.entity = ToEntity(body.GetUserData());
        hit.normal = FromJolt(
            body.GetWorldSpaceSurfaceNormal(found.mHit.mSubShapeID2, ToJolt(hit.position)));
        if (Dot(hit.normal, way) > 0.0f) {
            hit.normal = -hit.normal; // the wall was hit from behind
        }
    }
    return hit;
}

void Physics::Push(Entity entity, Vec3 strength, std::optional<Vec3> at) {
    World& world = impl_->world;
    while (world.IsValid(entity) && !world.TryGet<RigidBody>(entity)) {
        entity = world.Parent(entity);
    }
    if (!world.IsValid(entity) || world.TryGet<CharacterController>(entity)) {
        return;
    }
    if (!impl_->falling.contains(entity)) {
        impl_->SyncFalling(entity, world.Get<RigidBody>(entity)); // it was made just now
    }
    const JPH::BodyID body = impl_->falling.at(entity).body;
    if (body.IsInvalid()) {
        return;
    }
    JPH::BodyInterface& bodies = impl_->system.GetBodyInterface();
    if (at) {
        bodies.AddImpulse(body, ToJolt(strength), ToJolt(*at));
    } else {
        bodies.AddImpulse(body, ToJolt(strength));
    }
}

} // namespace engine
