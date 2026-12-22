#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "engine/api.h"
#include "engine/world.h"

namespace engine {

// Descriptions of the engine's data types. C++ cannot list the fields of a
// struct by itself, so component_types.cpp does it once by hand. The Inspector
// and scene files both read these descriptions, and Lua will later.

// Decides how a field is shown and saved.
enum class FieldKind { Bool, Float, Vector, Color, Choice, Mesh, Texture };

// A Choice is stored as the position in Field::choices.
using FieldValue = std::variant<bool, float, Vec3, int, AssetId>;

struct Field {
    std::string name;
    FieldKind kind = FieldKind::Bool;
    std::function<FieldValue(const void* object)> get;
    std::function<void(void* object, const FieldValue& value)> set;

    std::vector<std::string> choices;
    float dragSpeed = 0.05f; // how fast dragging changes a number
    float minimum = 0.0f;    // no limits when minimum and maximum are equal
    float maximum = 0.0f;
};

struct ComponentType {
    std::string name;
    std::vector<Field> fields;
    bool removable = true;

    // `find` returns nullptr when the entity does not have the component.
    std::function<void*(World&, Entity)> find;
    std::function<void*(World&, Entity)> add;
    std::function<void(World&, Entity)> remove;
};

// Every component except Name, which all entities have anyway.
ENGINE_API const std::vector<ComponentType>& ComponentTypes();

// Returns nullptr when there is no such component.
ENGINE_API const ComponentType* FindComponentType(std::string_view name);

// The fields of Environment.
ENGINE_API const std::vector<Field>& EnvironmentFields();

} // namespace engine
