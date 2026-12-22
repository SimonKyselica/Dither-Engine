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
// then work by themselves.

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
    AssetId texture = AssetId::None;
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

using AllComponents = std::tuple<Name, Transform, MeshRenderer, Light, Camera>;

namespace detail {
template <typename T, typename List>
inline constexpr bool kIsInList = false;
template <typename T, typename... Items>
inline constexpr bool kIsInList<T, std::tuple<Items...>> = (std::is_same_v<T, Items> || ...);
} // namespace detail

template <typename T>
concept Component = detail::kIsInList<T, AllComponents>;

} // namespace engine
