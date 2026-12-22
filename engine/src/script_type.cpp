#include "engine/script_type.h"

#include <utility>

#include "engine/script.h"

#include "json_text.h"

namespace engine {
namespace {

std::optional<FieldValue> SavedValue(const ScriptSlot& slot, const Field& field) {
    const auto found = slot.values.find(field.name);
    if (found == slot.values.end()) {
        return std::nullopt;
    }
    std::string ignored;
    const auto json = ParseJson(found->second, ignored);
    return json ? ValueFromJson(*json, field) : std::nullopt;
}

} // namespace

void DescribeSavedFields(ScriptType& type) {
    const std::unique_ptr<Script> example = type.create();
    type.savedFields.clear();
    for (const Field& field : type.fields) {
        Field saved = field;
        saved.get = [field, standard = field.get(example.get())](const void* slot) {
            return SavedValue(*static_cast<const ScriptSlot*>(slot), field).value_or(standard);
        };
        saved.set = [field](void* slot, const FieldValue& value) {
            static_cast<ScriptSlot*>(slot)->values[field.name] =
                ToShortText(ValueToJson(value, field));
        };
        type.savedFields.push_back(std::move(saved));
    }
}

std::vector<std::string> ApplySavedValues(const ScriptType& type, const ScriptSlot& slot,
                                          Script& script) {
    std::vector<std::string> problems;
    for (const Field& field : type.fields) {
        if (const auto value = SavedValue(slot, field)) {
            field.set(&script, *value);
        } else if (slot.values.contains(field.name)) {
            problems.push_back(type.name + "." + field.name +
                               " has a saved value of another kind, so it is not used.");
        }
    }
    return problems;
}

} // namespace engine
