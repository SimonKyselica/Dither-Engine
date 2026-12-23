#include "json_text.h"

#include <algorithm>
#include <limits>

namespace engine {
namespace {

void Write(const Json& value, int depth, std::string& out) {
    const auto newLine = [&out](int level) {
        out += '\n';
        out.append(static_cast<std::size_t>(level) * 2, ' ');
    };
    const bool isObject = value.is_object();
    if (!value.is_structured() || value.empty()) {
        out += ToShortText(value);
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
            out += ToShortText(Json(item.key())) + ": ";
        }
        Write(*item, depth + 1, out);
    }
    if (!oneLine) {
        newLine(depth);
    }
    out += isObject ? '}' : ']';
}

} // namespace

std::string ToShortText(const Json& json) {
    // Text that is not valid UTF-8 is repaired instead of stopping the save.
    return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string ToReadableText(const Json& json) {
    std::string text;
    Write(json, 0, text);
    text += '\n';
    return text;
}

std::optional<Json> ParseJson(std::string_view text, std::string& error) {
    try {
        return Json::parse(text);
    } catch (const Json::parse_error& problem) {
        error = std::string("This is not valid JSON: ") + problem.what();
        return std::nullopt;
    }
}

std::optional<FieldValue> ValueFromJson(const Json& json, const Field& field) {
    switch (field.kind) {
    case FieldKind::Bool:
        return json.is_boolean() ? std::optional<FieldValue>(json.get<bool>()) : std::nullopt;
    case FieldKind::Float:
        return json.is_number() ? std::optional<FieldValue>(json.get<float>()) : std::nullopt;
    case FieldKind::Integer: {
        if (!json.is_number_integer()) {
            return std::nullopt;
        }
        const auto number = json.get<std::int64_t>();
        return number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max()
                   ? std::optional<FieldValue>(static_cast<int>(number))
                   : std::nullopt;
    }
    case FieldKind::Text:
    case FieldKind::Animation:
        return json.is_string() ? std::optional<FieldValue>(json.get<std::string>())
                                : std::nullopt;
    case FieldKind::Vector:
    case FieldKind::Color: {
        const auto isNumber = [](const Json& item) { return item.is_number(); };
        if (!json.is_array() || json.size() != 3 ||
            !std::all_of(json.begin(), json.end(), isNumber)) {
            return std::nullopt;
        }
        return Vec3{json[0].get<float>(), json[1].get<float>(), json[2].get<float>()};
    }
    case FieldKind::Choice: {
        const auto choice = json.is_string() ? std::find(field.choices.begin(), field.choices.end(),
                                                         json.get<std::string>())
                                             : field.choices.end();
        if (choice == field.choices.end()) {
            return std::nullopt;
        }
        return static_cast<int>(choice - field.choices.begin());
    }
    case FieldKind::Mesh:
    case FieldKind::Material:
    case FieldKind::Texture:
    case FieldKind::Sound:
        return json.is_string() ? std::optional<FieldValue>(Asset(json.get<std::string>()))
                                : std::nullopt;
    }
    return std::nullopt;
}

Json ValueToJson(const FieldValue& value, const Field& field) {
    switch (field.kind) {
    case FieldKind::Bool:
        return std::get<bool>(value);
    case FieldKind::Float:
        return std::get<float>(value);
    case FieldKind::Integer:
        return std::get<int>(value);
    case FieldKind::Text:
    case FieldKind::Animation:
        return std::get<std::string>(value);
    case FieldKind::Vector:
    case FieldKind::Color: {
        const Vec3 v = std::get<Vec3>(value);
        return Json::array({v.x, v.y, v.z});
    }
    case FieldKind::Choice:
        // Saved by name, so the order in the code may change later.
        return field.choices.at(static_cast<std::size_t>(std::get<int>(value)));
    case FieldKind::Mesh:
    case FieldKind::Material:
    case FieldKind::Texture:
    case FieldKind::Sound:
        return AssetName(std::get<AssetId>(value));
    }
    return nullptr;
}

Json FieldToJson(const Field& field, const void* object) {
    return ValueToJson(field.get(object), field);
}

Json FieldsToJson(const std::vector<Field>& fields, const void* object) {
    Json json = Json::object();
    for (const Field& field : fields) {
        json[field.name] = FieldToJson(field, object);
    }
    return json;
}

void ReadFields(const Json& json, const std::string& owner, const std::vector<Field>& fields,
                void* object, std::vector<std::string>& warnings) {
    if (!json.is_object()) {
        warnings.push_back(owner + " is not an object");
        return;
    }
    for (const auto& [key, value] : json.items()) {
        const auto field = std::find_if(fields.begin(), fields.end(), [&key](const Field& f) {
            return f.name == key || (!f.oldName.empty() && f.oldName == key);
        });
        if (field == fields.end()) {
            warnings.push_back(owner + " has no field \"" + key + "\"");
        } else if (const auto read = ValueFromJson(value, *field)) {
            field->set(object, *read);
        } else {
            warnings.push_back(owner + "." + key + " has a value of the wrong kind");
        }
    }
}

void AddMissing(Json& into, const Json& from) {
    if (!into.is_object() || !from.is_object()) {
        return;
    }
    for (const auto& [key, value] : from.items()) {
        if (const auto found = into.find(key); found == into.end()) {
            into[key] = value;
        } else {
            AddMissing(*found, value);
        }
    }
}

} // namespace engine
