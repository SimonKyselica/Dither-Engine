#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "engine/asset_id.h"
#include "engine/math.h"
#include "engine/pose.h"

namespace engine {

// Components are plain data. The code that acts on them lives elsewhere.
//
// To add a component: write its struct here, list it in AllComponents below, and
// describe its fields in component_types.cpp. Saving, loading and the Inspector
// then work by themselves. Name, PrefabLink and Scripts are the exceptions.

struct Name {
    std::string value;
};

// Where the entity is, relative to its parent.
struct Transform {
    Vec3 position;
    Vec3 rotation; // degrees
    Vec3 scale{1.0f, 1.0f, 1.0f};

    // Turns towards an angle the short way round, but not further than `step`.
    // Call it every frame with speed * dt for a smooth movement.
    void RotateTowardsY(float degrees, float step) {
        const float left = std::remainder(degrees - rotation.y, 360.0f);
        rotation.y = std::abs(left) <= step ? degrees : rotation.y + std::copysign(step, left);
    }
};

struct MeshRenderer {
    AssetId mesh = AssetId::None;
    // A material file, or simply a picture. None means: what the mesh itself says.
    AssetId material = AssetId::None;
    Vec3 tint{1.0f, 1.0f, 1.0f};
    bool lit = true; // false = always full brightness, for lamps and screens
};

struct Light {
    enum class Type { Point, Directional };

    Type type = Type::Point;
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 8.0f; // Point lights only: the light fades to nothing here.
};

// The game is seen through the first entity in the Hierarchy that has a Camera. It
// looks along its own -Z direction.
struct Camera {
    float fieldOfView = 60.0f; // degrees, from top to bottom
};

// Makes an object solid: people and falling things stop at it, and rays hit it.
//
// The object stays where it is until a script moves it. Doors and lifts push away
// what is in their way. To make an object fall by itself, add a RigidBody too.
struct Collider {
    // Mesh is exactly the visible shape. The others are cheaper, and nothing gets
    // stuck on their details. Moving things and triggers cannot be hollow: for them,
    // Mesh is the shape you would get by wrapping the object in paper.
    enum class Shape { Mesh, Box, Sphere, Capsule };

    Shape shape = Shape::Mesh;
    // For the other shapes. A Sphere uses only the X of its size. A Capsule stands
    // upright and uses X and Y.
    Vec3 center;
    Vec3 size{1.0f, 1.0f, 1.0f};
    // Stops nothing, but scripts are told who goes in and out: Script::OnTriggerEnter.
    bool trigger = false;
    bool operator==(const Collider&) const = default;
};

// Lets an object fall, roll and be pushed. Its shape is made of its own Collider
// and all those below it.
struct RigidBody {
    float mass = 10.0f; // kilograms
    bool operator==(const RigidBody&) const = default;
};

// Lets a person or a monster walk around: it stops at walls, climbs stairs, falls
// and jumps. The entity's own position is on the floor, between the feet. It needs
// no Collider, and those below it are ignored.
struct CharacterController {
    float height = 1.8f;
    float crouchHeight = 1.0f;
    float radius = 0.3f;
    float stepHeight = 0.35f;    // the highest step that it can climb
    float steepestSlope = 50.0f; // degrees

    // --- For scripts. These are not saved.

    // Units per second. Set X and Z in every frame to walk, and Y to jump. After
    // that, this is what remained of it: walls make it slower, and gravity changes Y.
    Vec3 velocity;
    bool wantsToCrouch = false;
    bool crouching = false; // stays true while there is no room to stand up
    bool onGround = false;
};

// Plays the animations of a model from Blender: of the object that it is on, or of
// those below it. To change to another animation, simply give it another name:
//
//   TryGet<Animator>()->animation = "Walk";
struct Animator {
    std::string animation; // the name from Blender; empty means standing still
    bool loop = true;      // starts again at the end
    float speed = 1.0f;    // 2 is twice as fast, and 0 stops it
    float blendTime = 0.2f; // seconds to move over from one animation to the next

    // --- For scripts. These are not saved.

    float time = 0.0f;     // seconds since the beginning of the animation
    float length = 0.0f;   // of the whole animation
    bool finished = false; // reached the end, without `loop`

    // Changes to an animation. You can call this in every frame, because it does nothing
    // if that is the current one already, even if it has finished.
    void Play(const std::string& name, bool repeat = true) {
        if (name != animation) {
            Restart(name, repeat);
        }
        loop = repeat;
    }

    // Always starts from the beginning, for example for one attack after another:
    // Restart("Attack", false)
    void Restart(const std::string& name, bool repeat = true) {
        animation = name;
        loop = repeat;
        time = state.previousTime = 0.0f;
        finished = false;
        state.started = true;
    }

    // Whether the animation came past this moment since the last frame. With this, a
    // footstep sounds exactly when the foot touches the floor.
    bool Passed(float moment) const {
        const float before = state.previousTime;
        return time >= before ? before <= moment && moment < time
                              : before <= moment || moment < time; // it started again
    }

    AnimatorState state; // only for the engine
};

// Makes an object sound, such as a lamp that hums or a radio. Scripts play short sounds
// with PlaySound instead.
struct Sound {
    AssetId file = AssetId::None;
    float volume = 1.0f;
    float pitch = 1.0f;  // 2 is twice as high, and twice as fast
    float range = 10.0f; // the sound fades to nothing here
    bool loop = true;    // starts again at the end
    bool playing = true; // from the beginning; scripts can switch it off and on
};

// Connects an entity with the prefab or model it was copied from. The engine
// looks after this one by itself; see prefab.h.
struct PrefabLink {
    AssetId source = AssetId::None; // the file, for the top entity of a copy
    std::string key;                // which entity of the file this one was
    // Changes from the scene file that fit nothing in the prefab, as JSON. They
    // are kept in case the missing object or file comes back.
    std::string unused;
};

// A script on an entity, as it is saved. This is only text, so a scene can be
// opened and saved even while the game code does not compile. The running scripts
// themselves belong to ScriptRunner.
struct ScriptSlot {
    std::string type; // the name of the class
    // What was set in the Inspector, as JSON: {"speed", "2.5"}. All other values
    // are the ones in the code.
    std::map<std::string, std::string> values;
};

// All scripts of an entity. Each kind can only be there once.
struct Scripts {
    std::vector<ScriptSlot> list;

    ScriptSlot* Find(const std::string& type) {
        const auto found = std::find_if(list.begin(), list.end(),
                                        [&type](const auto& slot) { return slot.type == type; });
        return found != list.end() ? &*found : nullptr;
    }
};

using AllComponents =
    std::tuple<Name, Transform, MeshRenderer, Light, Camera, Collider, RigidBody,
               CharacterController, Animator, Sound, PrefabLink, Scripts>;

namespace detail {
template <typename T, typename List>
inline constexpr bool kIsInList = false;
template <typename T, typename... Items>
inline constexpr bool kIsInList<T, std::tuple<Items...>> = (std::is_same_v<T, Items> || ...);
} // namespace detail

template <typename T>
concept Component = detail::kIsInList<T, AllComponents>;

} // namespace engine
