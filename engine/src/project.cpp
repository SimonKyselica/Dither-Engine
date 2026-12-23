#include "engine/project.h"

#include <cstdint>
#include <utility>

#include "engine/component_types.h"
#include "json_text.h"

namespace engine {
namespace {

constexpr int kProjectFormat = 1;

std::vector<InputAction> ReadInput(const Json& json, std::vector<std::string>& warnings) {
    std::vector<InputAction> actions;
    if (!json.is_object()) {
        warnings.push_back("\"input\" is not an object");
        return actions;
    }
    for (const auto& [name, controls] : json.items()) {
        InputAction action{.name = name, .bindings = {}};
        if (!controls.is_object()) {
            warnings.push_back("the input action \"" + name + "\" is not an object");
            continue;
        }
        for (const auto& [control, amount] : controls.items()) {
            const auto id = FindControl(control);
            if (!id) {
                warnings.push_back(name + ": there is no key or button called \"" + control + "\"");
            } else if (!amount.is_number()) {
                warnings.push_back(name + ": the amount for \"" + control + "\" is not a number");
            } else {
                action.bindings.push_back({*id, amount.get<float>()});
            }
        }
        actions.push_back(std::move(action));
    }
    return actions;
}

} // namespace

std::string ProjectToText(const Project& project) {
    Json json;
    json["format"] = kProjectFormat;
    json["name"] = project.name;
    json["startScene"] = project.startScene;
    json["window"] = FieldsToJson(WindowFields(), &project.window);
    json["look"] = FieldsToJson(LookFields(), &project.look);
    Json& input = json["input"] = Json::object();
    for (const InputAction& action : project.input) {
        Json& controls = input[action.name] = Json::object();
        for (const InputBinding& binding : action.bindings) {
            controls[ControlNames().at(static_cast<std::size_t>(binding.control))] = binding.amount;
        }
    }
    return ToReadableText(json);
}

bool ProjectFromText(std::string_view text, Project& project, std::string& error,
                     std::vector<std::string>& warnings) {
    const auto json = ParseJson(text, error);
    if (!json) {
        return false;
    }
    const auto format = json->is_object() ? json->find("format") : json->end();
    if (!json->is_object() || format == json->end() || !format->is_number_integer()) {
        error = "This is not a project file.";
        return false;
    }
    if (format->get<std::int64_t>() != kProjectFormat) {
        error = "This project was made by a different version of the engine.";
        return false;
    }
    Project read;
    for (const auto& [key, value] : json->items()) {
        if (key == "name" && value.is_string()) {
            read.name = value.get<std::string>();
        } else if (key == "startScene" && value.is_string()) {
            read.startScene = value.get<std::string>();
        } else if (key == "window") {
            ReadFields(value, "window", WindowFields(), &read.window, warnings);
        } else if (key == "look") {
            ReadFields(value, "look", LookFields(), &read.look, warnings);
        } else if (key == "input") {
            read.input = ReadInput(value, warnings);
        } else if (key != "format") {
            warnings.push_back("unknown entry \"" + key + "\"");
        }
    }
    project = std::move(read);
    return true;
}

} // namespace engine
