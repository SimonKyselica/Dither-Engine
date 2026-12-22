#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "engine/component_types.h"

namespace engine {

// The usual JSON type with two changes: keys stay in the order they are added,
// and numbers are floats. With doubles, 0.1 would be saved as
// 0.10000000149011612.
using Json = nlohmann::basic_json<nlohmann::ordered_map, std::vector, std::string, bool,
                                  std::int64_t, std::uint64_t, float>;

// Readable text with one value per line, except that simple lists such as
// [0.0, 1.5, 0.0] stay on a single line.
std::string ToReadableText(const Json& json);

// Everything on one line.
std::string ToShortText(const Json& json);

// Returns nothing and sets `error` if the text is not JSON.
std::optional<Json> ParseJson(std::string_view text, std::string& error);

// Returns nothing if the JSON has the wrong kind for this field.
std::optional<FieldValue> ValueFromJson(const Json& json, const Field& field);
Json ValueToJson(const FieldValue& value, const Field& field);

Json FieldToJson(const Field& field, const void* object);
Json FieldsToJson(const std::vector<Field>& fields, const void* object);

// Sets the fields that the JSON contains and leaves the others alone. Adds a
// warning for everything it does not understand. `owner` says whose fields they
// are.
void ReadFields(const Json& json, const std::string& owner, const std::vector<Field>& fields,
                void* object, std::vector<std::string>& warnings);

// Adds what `into` does not have yet, also inside objects within it.
void AddMissing(Json& into, const Json& from);

} // namespace engine
