#include "engine/scene_file.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "engine/component_types.h"
#include "engine/path_text.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

// Increase this when old files can no longer be read as they are.
constexpr int kSceneFormat = 1;

// The usual JSON type with two changes: keys stay in the order they are added,
// and numbers are floats. With doubles, 0.1 would be saved as
// 0.10000000149011612.
using Json = nlohmann::basic_json<nlohmann::ordered_map, std::vector, std::string, bool,
                                  std::int64_t, std::uint64_t, float>;

// --- Writing ----------------------------------------------------------------

std::string ToText(const Json& value) {
    // Text that is not valid UTF-8 is repaired instead of stopping the save.
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

// Writes one value per line, except that simple lists such as [0.0, 1.5, 0.0]
// stay on a single line.
void Write(const Json& value, int depth, std::string& out) {
    const auto newLine = [&out](int level) {
        out += '\n';
        out.append(static_cast<std::size_t>(level) * 2, ' ');
    };
    const bool isObject = value.is_object();
    if (!value.is_structured() || value.empty()) {
        out += ToText(value);
        return;
    }
    const bool oneLine = !isObject && std::none_of(value.begin(), value.end(), [](const Json& item) {
        return item.is_structured();
    });

    out += isObject ? '{' : '[';
    bool first = true;
    for (auto item = value.begin(); item != value.end(); ++item) {
        if (!first) {
            out += oneLine ? ", " : ",";
        }
        first = false;
        if (!oneLine) {
            newLine(depth + 1);
        }
        if (isObject) {
            out += ToText(Json(item.key())) + ": ";
        }
        Write(*item, depth + 1, out);
    }
    if (!oneLine) {
        newLine(depth);
    }
    out += isObject ? '}' : ']';
}

Json FieldToJson(const Field& field, const void* object) {
    const FieldValue value = field.get(object);
    switch (field.kind) {
    case FieldKind::Bool:
        return std::get<bool>(value);
    case FieldKind::Float:
        return std::get<float>(value);
    case FieldKind::Vector:
    case FieldKind::Color: {
        const Vec3 v = std::get<Vec3>(value);
        return Json::array({v.x, v.y, v.z});
    }
    case FieldKind::Choice:
        // Saved by name, so the order in the code may change later.
        return field.choices.at(static_cast<std::size_t>(std::get<int>(value)));
    case FieldKind::Mesh:
    case FieldKind::Texture:
        return AssetName(std::get<AssetId>(value));
    }
    return nullptr;
}

Json FieldsToJson(const std::vector<Field>& fields, const void* object) {
    Json json = Json::object();
    for (const Field& field : fields) {
        json[field.name] = FieldToJson(field, object);
    }
    return json;
}

Json EntityToJson(World& world, Entity entity) {
    Json json;
    json["name"] = world.Get<Name>(entity).value;
    Json& components = json["components"] = Json::object();
    for (const ComponentType& type : ComponentTypes()) {
        if (const void* component = type.find(world, entity)) {
            components[type.name] = FieldsToJson(type.fields, component);
        }
    }
    if (!world.Children(entity).empty()) {
        Json& children = json["children"] = Json::array();
        for (const Entity child : world.Children(entity)) {
            children.push_back(EntityToJson(world, child));
        }
    }
    return json;
}

// --- Reading ----------------------------------------------------------------

class Reader {
public:
    Reader(World& world, std::vector<std::string>& warnings) : world_(world), warnings_(warnings) {}

    void ReadEntities(const Json& list, Entity parent) {
        if (!list.is_array()) {
            Warn("\"children\" is not a list");
            return;
        }
        for (const Json& json : list) {
            if (json.is_object()) {
                ReadEntity(json, parent);
            } else {
                Warn("an entity is not an object");
            }
        }
    }

    void ReadFields(const Json& json, const std::string& typeName, const std::vector<Field>& fields,
                    void* object) {
        if (!json.is_object()) {
            Warn(typeName + " is not an object");
            return;
        }
        for (const auto& [key, value] : json.items()) {
            const auto field = std::find_if(fields.begin(), fields.end(),
                                            [&key](const Field& f) { return f.name == key; });
            if (field == fields.end()) {
                Warn(typeName + " has no field \"" + key + "\"");
            } else if (!ReadField(value, *field, object)) {
                Warn(typeName + "." + key + " has a value of the wrong kind");
            }
        }
    }

private:
    void ReadEntity(const Json& json, Entity parent) {
        const auto name = json.find("name");
        const bool hasName = name != json.end() && name->is_string();
        const Entity entity =
            world_.CreateEntity(hasName ? name->get<std::string>() : "Unnamed", parent);
        const std::string outerEntity = std::exchange(entityName_, world_.Get<Name>(entity).value);
        if (!hasName) {
            Warn("the name is missing");
        }
        for (const auto& [key, value] : json.items()) {
            if (key == "components") {
                ReadComponents(value, entity);
            } else if (key == "children") {
                ReadEntities(value, entity);
            } else if (key != "name") {
                Warn("unknown entry \"" + key + "\"");
            }
        }
        entityName_ = outerEntity;
    }

    void ReadComponents(const Json& json, Entity entity) {
        if (!json.is_object()) {
            Warn("\"components\" is not an object");
            return;
        }
        for (const auto& [name, value] : json.items()) {
            if (const ComponentType* type = FindComponentType(name)) {
                ReadFields(value, name, type->fields, type->add(world_, entity));
            } else {
                Warn("unknown component \"" + name + "\"");
            }
        }
    }

    // Returns false, and changes nothing, if the value has the wrong kind.
    static bool ReadField(const Json& json, const Field& field, void* object) {
        switch (field.kind) {
        case FieldKind::Bool:
            if (!json.is_boolean()) {
                return false;
            }
            field.set(object, json.get<bool>());
            return true;
        case FieldKind::Float:
            if (!json.is_number()) {
                return false;
            }
            field.set(object, json.get<float>());
            return true;
        case FieldKind::Vector:
        case FieldKind::Color: {
            const auto isNumber = [](const Json& item) { return item.is_number(); };
            if (!json.is_array() || json.size() != 3 ||
                !std::all_of(json.begin(), json.end(), isNumber)) {
                return false;
            }
            field.set(object,
                      Vec3{json[0].get<float>(), json[1].get<float>(), json[2].get<float>()});
            return true;
        }
        case FieldKind::Choice: {
            const auto choice = json.is_string() ? std::find(field.choices.begin(),
                                                             field.choices.end(),
                                                             json.get<std::string>())
                                                 : field.choices.end();
            if (choice == field.choices.end()) {
                return false;
            }
            field.set(object, static_cast<int>(choice - field.choices.begin()));
            return true;
        }
        case FieldKind::Mesh:
        case FieldKind::Texture:
            if (!json.is_string()) {
                return false;
            }
            field.set(object, Asset(json.get<std::string>()));
            return true;
        }
        return false;
    }

    void Warn(const std::string& problem) {
        warnings_.push_back(entityName_.empty() ? problem : entityName_ + ": " + problem);
    }

    World& world_;
    std::vector<std::string>& warnings_;
    std::string entityName_; // the entity being read, for warnings
};

} // namespace

std::string SceneToText(World& world) {
    Json json;
    json["format"] = kSceneFormat;
    json["environment"] = FieldsToJson(EnvironmentFields(), &world.environment);
    Json& entities = json["entities"] = Json::array();
    for (const Entity entity : world.Roots()) {
        entities.push_back(EntityToJson(world, entity));
    }
    std::string text;
    Write(json, 0, text);
    text += '\n';
    return text;
}

SceneLoadResult SceneFromText(std::string_view text, World& world) {
    SceneLoadResult result;

    // Check everything that can fail before touching the world.
    Json json;
    try {
        json = Json::parse(text);
    } catch (const Json::parse_error& problem) {
        result.error = std::string("This is not valid JSON: ") + problem.what();
        return result;
    }
    const auto format = json.is_object() ? json.find("format") : json.end();
    if (!json.is_object() || format == json.end() || !format->is_number_integer()) {
        result.error = "This is not a scene file.";
        return result;
    }
    if (format->get<std::int64_t>() != kSceneFormat) {
        result.error = "This scene was made by a different version of the engine (format " +
                       ToText(*format) + ", expected " + std::to_string(kSceneFormat) + ").";
        return result;
    }
    const auto entities = json.find("entities");
    if (entities == json.end() || !entities->is_array()) {
        result.error = "This scene file has no list of entities.";
        return result;
    }

    world.Clear();
    Reader reader(world, result.warnings);
    if (const auto environment = json.find("environment"); environment != json.end()) {
        reader.ReadFields(*environment, "environment", EnvironmentFields(), &world.environment);
    }
    reader.ReadEntities(*entities, kNoEntity);
    return result;
}

bool SaveScene(World& world, const fs::path& file, std::string& error) {
    // Write a second file first and then swap them. If the computer crashes
    // halfway, the old scene is still there.
    fs::path temporary = file;
    temporary += ".tmp";
    std::error_code code;
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << SceneToText(world);
        stream.close();
        if (!stream) {
            error = "Cannot write to " + PathText(temporary);
            fs::remove(temporary, code);
            return false;
        }
    }
    fs::rename(temporary, file, code);
    if (code) {
        error = "Cannot replace " + PathText(file) + ": " + code.message();
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    error.clear();
    return true;
}

SceneLoadResult LoadScene(const fs::path& file, World& world) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return {.error = "Cannot open scene " + PathText(file), .warnings = {}};
    }
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    return SceneFromText(text, world);
}

} // namespace engine
