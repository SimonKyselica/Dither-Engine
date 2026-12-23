#include "engine/script_type.h"

#include <algorithm>
#include <exception>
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

bool PrepareScripts(std::vector<ScriptType>& scripts, std::string& error) {
    std::sort(scripts.begin(), scripts.end(),
              [](const auto& a, const auto& b) { return a.name < b.name; });
    for (std::size_t i = 1; i < scripts.size(); ++i) {
        if (scripts[i].name == scripts[i - 1].name) {
            error = "Two scripts are called " + scripts[i].name + ":\n" + scripts[i - 1].file +
                    "\n" + scripts[i].file;
            return false;
        }
    }
    for (ScriptType& type : scripts) {
        try {
            DescribeSavedFields(type);
        } catch (const std::exception& problem) {
            error = "The script " + type.name + " cannot be created: " + problem.what();
            return false;
        }
    }
    error.clear();
    return true;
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
