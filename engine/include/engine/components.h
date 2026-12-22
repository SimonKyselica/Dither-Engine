#pragma once

#include <concepts>
#include <cstdint>
#include <string>

#include "engine/math.h"

namespace engine {

// Components are plain data. The code that acts on them lives elsewhere.

struct Name {
    std::string value;
};

struct Transform {
    Vec3 position;
    Vec3 rotation; // degrees
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

// Meshes and textures live on the graphics card. Components only hold a number
// that refers to them, so many entities can share one mesh.
enum class MeshId : std::uint32_t { None = 0 };
enum class TextureId : std::uint32_t { None = 0 };

struct MeshRenderer {
    MeshId mesh = MeshId::None;
    TextureId texture = TextureId::None;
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

// Every component type is listed here and prepared in World's constructor.
// See the note there for why this matters.
template <typename T>
concept Component = std::same_as<T, Name> || std::same_as<T, Transform> ||
                    std::same_as<T, MeshRenderer> || std::same_as<T, Light>;

} // namespace engine
