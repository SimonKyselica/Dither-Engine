#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "engine/api.h"

namespace engine {

// What a file in the project folder is used for, judging by its name.
enum class FileKind { Other, Picture, Material, Model, Prefab, Scene, Sound };
ENGINE_API FileKind KindOfFile(std::string_view name);

ENGINE_API bool FileExists(const std::filesystem::path& file);

// Returns everything in a file, or nothing if it cannot be opened.
ENGINE_API std::optional<std::string> ReadWholeFile(const std::filesystem::path& file);

// Replaces a file, or creates it together with its folder. If this fails, or the
// computer crashes halfway, an existing file stays as it was.
ENGINE_API bool WriteWholeFile(const std::filesystem::path& file, std::string_view contents,
                               std::string& error);

} // namespace engine
