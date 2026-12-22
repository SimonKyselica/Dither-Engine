#pragma once

#include <string>
#include <tuple>
#include <type_traits>

#include "engine/asset_id.h"
#include "engine/math.h"

namespace engine {

// Components are plain data. The code that acts on them lives elsewhere.
//
// To add a component: write its struct here, list it in AllComponents below, and
// describe its fields in component_types.cpp. Saving, loading and the Inspector
// then work by themselves. Name and PrefabLink are the exceptions.

struct Name {
    std::string value;
};

// Where the entity is, relative to its parent.
struct Transform {
    Vec3 position;
    Vec3 rotation; // degrees
    Vec3 scale{1.0f, 1.0f, 1.0f};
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

// Connects an entity with the prefab or model it was copied from. The engine
// looks after this one by itself; see prefab.h.
struct PrefabLink {
    AssetId source = AssetId::None; // the file, for the top entity of a copy
    std::string key;                // which entity of the file this one was
    // Changes from the scene file that fit nothing in the prefab, as JSON. They
    // are kept in case the missing object or file comes back.
    std::string unused;
};

using AllComponents = std::tuple<Name, Transform, MeshRenderer, Light, Camera, PrefabLink>;

namespace detail {
template <typename T, typename List>
inline constexpr bool kIsInList = false;
template <typename T, typename... Items>
inline constexpr bool kIsInList<T, std::tuple<Items...>> = (std::is_same_v<T, Items> || ...);
} // namespace detail

template <typename T>
concept Component = detail::kIsInList<T, AllComponents>;

} // namespace engine
