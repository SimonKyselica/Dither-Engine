#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "engine/api.h"
#include "engine/material.h"
#include "engine/model.h"
#include "engine/world.h"

namespace engine {

// Descriptions of the engine's data types. C++ cannot list the fields of a
// struct by itself, so component_types.cpp does it once by hand. The Inspector
// and scene files both read these descriptions, and Lua will later.

// Decides how a field is shown and saved.
// A Material can also be a picture, which is used as it is. An Animation is the name of
// one that the model of the same object has.
enum class FieldKind {
    Bool,
    Float,
    Integer,
    Text,
    Vector,
    Color,
    Choice,
    Mesh,
    Material,
    Texture,
    Sound,
    Animation
};

// A Choice is stored as the position in Field::choices.
using FieldValue = std::variant<bool, float, Vec3, int, AssetId, std::string>;

struct Field {
    std::string name;
    FieldKind kind = FieldKind::Bool;
    std::function<FieldValue(const void* object)> get;
    std::function<void(void* object, const FieldValue& value)> set;

    std::vector<std::string> choices;
    float dragSpeed = 0.05f; // how fast dragging changes a number
    float minimum = 0.0f;    // no limits when minimum and maximum are equal
    float maximum = 0.0f;
    std::string oldName; // still understood in older files
    // Whether the field does anything at the moment. Empty means always. The
    // Inspector hides it otherwise.
    std::function<bool(const void* object)> isUsed;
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

// Every component except Name and PrefabLink, which all entities have anyway, and
// Scripts, whose values are described in the game code.
ENGINE_API const std::vector<ComponentType>& ComponentTypes();

// Returns nullptr when there is no such component.
ENGINE_API const ComponentType* FindComponentType(std::string_view name);

// The fields of Environment.
ENGINE_API const std::vector<Field>& EnvironmentFields();

// The fields of Material and ModelSettings, which are saved in small files of
// their own.
ENGINE_API const std::vector<Field>& MaterialFields();
ENGINE_API const std::vector<Field>& ModelSettingsFields();

// The fields of RenderSettings and WindowSettings, which are part of the project file.
ENGINE_API const std::vector<Field>& LookFields();
ENGINE_API const std::vector<Field>& WindowFields();

// The text of such a file.
ENGINE_API std::string FieldsToText(const std::vector<Field>& fields, const void* object);

// Sets the fields that are in the text and leaves the others alone. Returns what
// was wrong, one line per problem, or an empty text.
ENGINE_API std::string FieldsFromText(std::string_view text, const std::vector<Field>& fields,
                                      void* object);

} // namespace engine
