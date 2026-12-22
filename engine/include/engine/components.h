#pragma once

#include <concepts>
#include <string>

namespace engine {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Components are plain data. The code that acts on them lives elsewhere.

struct Name {
    std::string value;
};

struct Transform {
    Vec3 position;
    Vec3 rotation; // degrees
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

// Every component type is listed here and prepared in World's constructor.
// See the note there for why this matters.
template <typename T>
concept Component = std::same_as<T, Name> || std::same_as<T, Transform>;

} // namespace engine
