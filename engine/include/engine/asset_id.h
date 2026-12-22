#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "engine/api.h"

namespace engine {

// Refers to a mesh, texture or other asset by name, but is as cheap as a number.
//
// The name is what scenes save, because it stays the same tomorrow. The number
// is only valid until the program closes. An asset can be named before it is
// loaded, or without existing at all, so a scene never forgets what it wanted.
enum class AssetId : std::uint32_t { None = 0 };

// Returns the number for a name. The same name always gives the same number.
// An empty name gives AssetId::None.
ENGINE_API AssetId Asset(std::string_view name);

// The name behind a number, or an empty text for AssetId::None.
ENGINE_API const std::string& AssetName(AssetId id);

// One more than the highest number in use. Useful for listing all assets.
ENGINE_API std::size_t AssetIdLimit();

} // namespace engine
