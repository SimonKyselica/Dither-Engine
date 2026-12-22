#include "engine/scene_file.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "engine/component_types.h"
#include "engine/files.h"
#include "engine/path_text.h"
#include "engine/prefab.h"
#include "json_text.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

// Increase this when old files can no longer be read as they are.
constexpr int kSceneFormat = 1;

// --- Writing ----------------------------------------------------------------
//
// A normal entity:
//   { "name": ..., "components": {...}, "scripts": {...}, "children": [...] }
//
// "scripts" holds only the values that were set in the Inspector:
//   { "Door": { "speed": 2.5 } }
//
// A copy of a prefab. Its components are only the changed fields, "inside" holds
// the changes to the entities within the prefab, and "children" is what was
// added. The value null means that something was removed.
//   { "name": ..., "prefab": "models/room.glb", "components": {...},
//     "inside": { "Door": { "components": {...}, "inside": {...} } },
//     "children": [...] }

Json EntityToJson(World& world, Entity entity);

Json ComponentsToJson(World& world, Entity entity) {
    Json components = Json::object();
    for (const ComponentType& type : ComponentTypes()) {
        if (const void* component = type.find(world, entity)) {
            components[type.name] = FieldsToJson(type.fields, component);
        }
    }
    return components;
}

Json ValuesToJson(const ScriptSlot& slot) {
    Json values = Json::object();
    std::string ignored;
    for (const auto& [name, value] : slot.values) {
        values[name] = ParseJson(value, ignored).value_or(Json());
    }
    return values;
}

Json ScriptsToJson(World& world, Entity entity) {
    Json json = Json::object();
    if (const Scripts* scripts = world.TryGet<Scripts>(entity)) {
        for (const ScriptSlot& slot : scripts->list) {
            json[slot.type] = ValuesToJson(slot);
        }
    }
    return json;
}

// Null means that a script, or the value of one, is not there any more.
Json ChangedScripts(World& world, Entity entity, World& prefab, Entity original) {
    Json json = Json::object();
    Scripts none;
    Scripts* now = world.TryGet<Scripts>(entity);
    Scripts* before = prefab.TryGet<Scripts>(original);
    now = now ? now : &none;
    before = before ? before : &none;
    for (const ScriptSlot& slot : now->list) {
        const ScriptSlot* old = before->Find(slot.type);
        Json values = ValuesToJson(slot);
        if (!old) {
            json[slot.type] = std::move(values);
            continue;
        }
        Json changed = Json::object();
        for (const auto& [name, value] : slot.values) {
            const auto oldValue = old->values.find(name);
            if (oldValue == old->values.end() || oldValue->second != value) {
                changed[name] = values[name];
            }
        }
        for (const auto& [name, value] : old->values) {
            if (!slot.values.contains(name)) {
                changed[name] = nullptr;
            }
        }
        if (!changed.empty()) {
            json[slot.type] = std::move(changed);
        }
    }
    for (const ScriptSlot& slot : before->list) {
        if (!now->Find(slot.type)) {
            json[slot.type] = nullptr;
        }
    }
    return json;
}

Json ChangedComponents(World& world, Entity entity, World& prefab, Entity original,
                       bool keepTransform) {
    Json components = Json::object();
    for (const ComponentType& type : ComponentTypes()) {
        const void* now = type.find(world, entity);
        const void* before = type.find(prefab, original);
        if (now && (!before || (keepTransform && type.name == "Transform"))) {
            components[type.name] = FieldsToJson(type.fields, now);
        } else if (now) {
            Json changed = Json::object();
            for (const Field& field : type.fields) {
                if (field.get(now) != field.get(before)) {
                    changed[field.name] = FieldToJson(field, now);
                }
            }
            if (!changed.empty()) {
                components[type.name] = std::move(changed);
            }
        } else if (before) {
            components[type.name] = nullptr;
        }
    }
    return components;
}

// Changes that fit nothing are saved again exactly as they were read.
Json UnusedChanges(World& world, Entity entity) {
    std::string ignored;
    const std::string& unused = world.Get<PrefabLink>(entity).unused;
    return unused.empty() ? Json::object() : ParseJson(unused, ignored).value_or(Json::object());
}

// Adds an entry only if there is something to say.
void AddTo(Json& json, const char* key, Json value, const Json& unused) {
    if (const auto more = unused.find(key); more != unused.end()) {
        AddMissing(value, *more);
    }
    if (!value.empty()) {
        json[key] = std::move(value);
    }
}

// Adds everything that differs between an entity and its original.
void WriteChanges(World& world, Entity entity, World& prefab, Entity original, bool isTop,
                  Json& json) {
    if (!isTop && world.Get<Name>(entity).value != prefab.Get<Name>(original).value) {
        json["name"] = world.Get<Name>(entity).value;
    }
    const Json unused = UnusedChanges(world, entity);
    AddTo(json, "components", ChangedComponents(world, entity, prefab, original, isTop), unused);
    AddTo(json, "scripts", ChangedScripts(world, entity, prefab, original), unused);

    Json inside = Json::object();
    std::vector<Entity> found;
    for (const Entity child : prefab.Children(original)) {
        const std::string& key = prefab.Get<PrefabLink>(child).key;
        const Entity copy = ChildWithKey(world, entity, key);
        if (copy == kNoEntity) {
            inside[key] = nullptr;
            continue;
        }
        found.push_back(copy);
        Json changes = Json::object();
        WriteChanges(world, copy, prefab, child, false, changes);
        if (!changes.empty()) {
            inside[key] = std::move(changes);
        }
    }
    AddTo(json, "inside", std::move(inside), unused);

    Json added = Json::array();
    for (const Entity child : world.Children(entity)) {
        if (std::find(found.begin(), found.end(), child) == found.end()) {
            added.push_back(EntityToJson(world, child));
        }
    }
    if (!added.empty()) {
        json["children"] = std::move(added);
    }
}

Json EntityToJson(World& world, Entity entity) {
    Json json;
    json["name"] = world.Get<Name>(entity).value;
    if (const AssetId source = world.Get<PrefabLink>(entity).source; source != AssetId::None) {
        json["prefab"] = AssetName(source);
        World* prefab = world.prefabs ? world.prefabs->FindPrefab(source) : nullptr;
        if (prefab && !prefab->Roots().empty()) {
            WriteChanges(world, entity, *prefab, prefab->Roots()[0], true, json);
            return json;
        }
        const Json unused = UnusedChanges(world, entity);
        AddTo(json, "components", ComponentsToJson(world, entity), unused);
        AddTo(json, "scripts", ScriptsToJson(world, entity), unused);
        AddTo(json, "inside", Json::object(), unused);
    } else {
        json["components"] = ComponentsToJson(world, entity);
        AddTo(json, "scripts", ScriptsToJson(world, entity), Json::object());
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
    Reader(World& world, SceneLoadResult& result) : world_(world), result_(result) {}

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

    void ReadEntity(const Json& json, Entity parent) {
        const auto name = json.find("name");
        const bool hasName = name != json.end() && name->is_string();
        const auto prefab = json.find("prefab");
        const AssetId source = prefab != json.end() && prefab->is_string()
                                   ? Asset(prefab->get<std::string>())
                                   : AssetId::None;

        Entity entity = source == AssetId::None ? kNoEntity : AddPrefab(world_, source, parent);
        const bool isMissing = source != AssetId::None && entity == kNoEntity;
        if (entity == kNoEntity) {
            entity = world_.CreateEntity("Unnamed", parent);
            world_.Get<PrefabLink>(entity).source = source;
        }
        if (hasName) {
            world_.Get<Name>(entity).value = name->get<std::string>();
        }
        const std::string outerEntity = std::exchange(entityName_, world_.Get<Name>(entity).value);
        if (!hasName) {
            Warn("the name is missing");
        }
        if (isMissing) {
            ReadMissingPrefab(json, entity);
        }
        for (const auto& [key, value] : json.items()) {
            if (key == "children") {
                ReadEntities(value, entity);
            } else if (key == "components") {
                if (!isMissing) {
                    ReadComponents(value, entity);
                }
            } else if (key == "scripts") {
                if (!isMissing) {
                    ReadScripts(value, entity);
                }
            } else if (key == "inside" && source != AssetId::None) {
                if (!isMissing) {
                    ReadInside(value, entity);
                }
            } else if (key != "name" && key != "prefab") {
                Warn("unknown entry \"" + key + "\"");
            }
        }
        entityName_ = outerEntity;
    }

    void ReadFields(const Json& json, const std::string& typeName, const std::vector<Field>& fields,
                    void* object) {
        std::vector<std::string> problems;
        engine::ReadFields(json, typeName, fields, object, problems);
        for (const std::string& problem : problems) {
            Warn(problem);
        }
    }

private:
    // The file of this prefab does not exist now. Keeps all changes for later.
    void ReadMissingPrefab(const Json& json, Entity entity) {
        PrefabLink& link = world_.Get<PrefabLink>(entity);
        Note(AssetName(link.source) + " is missing.");
        Json unused = Json::object();
        if (const auto components = json.find("components");
            components != json.end() && components->is_object()) {
            Json others = *components;
            if (const auto transform = others.find("Transform"); transform != others.end()) {
                Json only = Json::object();
                only["Transform"] = *transform;
                ReadComponents(only, entity);
                others.erase("Transform");
            }
            if (!others.empty()) {
                unused["components"] = std::move(others);
            }
        }
        for (const char* key : {"scripts", "inside"}) {
            if (const auto changes = json.find(key); changes != json.end()) {
                unused[key] = *changes;
            }
        }
        if (!unused.empty()) {
            link.unused = ToShortText(unused);
        }
    }

    void ReadComponents(const Json& json, Entity entity) {
        if (!json.is_object()) {
            Warn("\"components\" is not an object");
            return;
        }
        for (const auto& [name, value] : json.items()) {
            const ComponentType* type = FindComponentType(name);
            if (!type) {
                Warn("unknown component \"" + name + "\"");
            } else if (!value.is_null()) {
                void* component = type->find(world_, entity);
                ReadFields(value, name, type->fields,
                           component ? component : type->add(world_, entity));
            } else if (type->removable) {
                type->remove(world_, entity);
            }
        }
    }

    // Whether a script or value still exists in the code is seen later, when the
    // game is played. Here everything is kept.
    void ReadScripts(const Json& json, Entity entity) {
        if (!json.is_object()) {
            Warn("\"scripts\" is not an object");
            return;
        }
        for (const auto& [type, values] : json.items()) {
            Scripts* scripts = world_.TryGet<Scripts>(entity);
            if (values.is_null()) {
                if (scripts) {
                    std::erase_if(scripts->list,
                                  [&type](const ScriptSlot& slot) { return slot.type == type; });
                }
                continue;
            }
            if (!values.is_object()) {
                Warn("the values of the script \"" + type + "\" are not an object");
                continue;
            }
            scripts = scripts ? scripts : &world_.Add<Scripts>(entity);
            ScriptSlot* slot = scripts->Find(type);
            if (!slot) {
                slot = &scripts->list.emplace_back();
                slot->type = type;
            }
            for (const auto& [name, value] : values.items()) {
                if (value.is_null()) {
                    slot->values.erase(name);
                } else {
                    slot->values[name] = ToShortText(value);
                }
            }
        }
    }

    // Applies changes to the entities within a copy of a prefab.
    void ReadInside(const Json& json, Entity parent) {
        if (!json.is_object()) {
            Warn("\"inside\" is not an object");
            return;
        }
        Json unused = Json::object();
        for (const auto& [key, value] : json.items()) {
            const Entity entity = ChildWithKey(world_, parent, key);
            if (entity == kNoEntity) {
                unused[key] = value;
                if (!value.is_null()) {
                    Note("the prefab or model no longer contains \"" + key +
                         "\". Its changes are kept, but do nothing.");
                }
            } else if (value.is_null()) {
                world_.DestroyEntity(entity);
            } else if (!value.is_object()) {
                Warn("the changes to \"" + key + "\" are not an object");
            } else {
                ReadChanges(value, entity);
            }
        }
        if (!unused.empty()) {
            Json all = Json::object();
            all["inside"] = std::move(unused);
            world_.Get<PrefabLink>(parent).unused = ToShortText(all);
        }
    }

    void ReadChanges(const Json& json, Entity entity) {
        for (const auto& [key, value] : json.items()) {
            if (key == "name" && value.is_string()) {
                world_.Get<Name>(entity).value = value.get<std::string>();
            } else if (key == "components") {
                ReadComponents(value, entity);
            } else if (key == "scripts") {
                ReadScripts(value, entity);
            } else if (key == "inside") {
                ReadInside(value, entity);
            } else if (key == "children") {
                ReadEntities(value, entity);
            } else {
                Warn("unknown entry \"" + key + "\"");
            }
        }
    }

    std::string WithEntityName(const std::string& text) const {
        return entityName_.empty() ? text : entityName_ + ": " + text;
    }
    void Warn(const std::string& problem) { result_.warnings.push_back(WithEntityName(problem)); }
    void Note(const std::string& text) { result_.notes.push_back(WithEntityName(text)); }

    World& world_;
    SceneLoadResult& result_;
    std::string entityName_; // the entity being read, for warnings
};

// Checks what scenes and prefabs have in common. Returns nothing and sets
// `error` if the file cannot be used. `kind` is "scene" or "prefab".
std::optional<Json> ParseFile(std::string_view text, const std::string& kind, std::string& error) {
    auto json = ParseJson(text, error);
    if (!json) {
        return std::nullopt;
    }
    const auto format = json->is_object() ? json->find("format") : json->end();
    if (!json->is_object() || format == json->end() || !format->is_number_integer()) {
        error = "This is not a " + kind + " file.";
        return std::nullopt;
    }
    if (format->get<std::int64_t>() != kSceneFormat) {
        error = "This " + kind + " was made by a different version of the engine (format " +
                ToShortText(*format) + ", expected " + std::to_string(kSceneFormat) + ").";
        return std::nullopt;
    }
    return json;
}

} // namespace

std::string SceneToText(World& world) {
    Json json;
    json["format"] = kSceneFormat;
    json["environment"] = FieldsToJson(EnvironmentFields(), &world.environment);
    Json& entities = json["entities"] = Json::array();
    for (const Entity entity : world.Roots()) {
        entities.push_back(EntityToJson(world, entity));
    }
    return ToReadableText(json);
}

SceneLoadResult SceneFromText(std::string_view text, World& world) {
    SceneLoadResult result;

    // Check everything that can fail before touching the world.
    const auto json = ParseFile(text, "scene", result.error);
    if (!json) {
        return result;
    }
    const auto entities = json->find("entities");
    if (entities == json->end() || !entities->is_array()) {
        result.error = "This scene file has no list of entities.";
        return result;
    }

    world.Clear();
    Reader reader(world, result);
    if (const auto environment = json->find("environment"); environment != json->end()) {
        reader.ReadFields(*environment, "environment", EnvironmentFields(), &world.environment);
    }
    reader.ReadEntities(*entities, kNoEntity);
    return result;
}

std::string PrefabToText(World& world, Entity entity) {
    // A new version of a prefab begins with whatever the old version began with,
    // and not with a copy of itself.
    PrefabLink& link = world.Get<PrefabLink>(entity);
    const AssetId source = link.source;
    const AssetId edited = KindOfFile(AssetName(source)) == FileKind::Prefab ? source
                                                                             : AssetId::None;
    if (edited != AssetId::None) {
        World* prefab = world.prefabs ? world.prefabs->FindPrefab(edited) : nullptr;
        link.source = prefab && !prefab->Roots().empty()
                          ? prefab->Get<PrefabLink>(prefab->Roots()[0]).source
                          : AssetId::None;
    }
    // Where the object stands belongs to the scene and not to the prefab.
    Transform& transform = world.Get<Transform>(entity);
    const Transform placed = transform;
    transform.position = {};
    transform.rotation = {};

    Json json;
    json["format"] = kSceneFormat;
    json["prefab"] = EntityToJson(world, entity);

    world.Get<Transform>(entity) = placed;
    world.Get<PrefabLink>(entity).source = source;
    return ToReadableText(json);
}

SceneLoadResult PrefabFromText(std::string_view text, World& world) {
    SceneLoadResult result;
    const auto json = ParseFile(text, "prefab", result.error);
    if (!json) {
        return result;
    }
    const auto entity = json->find("prefab");
    if (entity == json->end() || !entity->is_object()) {
        result.error = "This prefab file has no object in it.";
        return result;
    }
    world.Clear();
    Reader(world, result).ReadEntity(*entity, kNoEntity);
    return result;
}

bool SaveScene(World& world, const fs::path& file, std::string& error) {
    return WriteWholeFile(file, SceneToText(world), error);
}

SceneLoadResult LoadScene(const fs::path& file, World& world) {
    const auto text = ReadWholeFile(file);
    if (!text) {
        return {.error = "Cannot open scene " + PathText(file), .warnings = {}, .notes = {}};
    }
    return SceneFromText(*text, world);
}

} // namespace engine
