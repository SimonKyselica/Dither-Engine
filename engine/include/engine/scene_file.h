#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"
#include "engine/world.h"

namespace engine {

struct SceneLoadResult {
    // Why the scene could not be loaded, or empty if it was. After an error the
    // world still holds what it held before.
    std::string error;

    // Parts that could not be understood and were replaced by default values.
    // Saving the scene now would lose them.
    std::vector<std::string> warnings;

    // Things worth knowing that are not lost, such as a missing prefab.
    std::vector<std::string> notes;

    bool Ok() const { return error.empty(); }
};

// Scenes are JSON text: easy to read, and easy to compare in Git. Saving the
// same scene twice always gives exactly the same text.
ENGINE_API std::string SceneToText(World& world);

// Replaces everything in the world with the scene. All entities get new IDs, so
// find them again afterwards.
ENGINE_API SceneLoadResult SceneFromText(std::string_view text, World& world);

// The same, with a file. If saving fails, an existing file stays as it was.
ENGINE_API bool SaveScene(World& world, const std::filesystem::path& file, std::string& error);
ENGINE_API SceneLoadResult LoadScene(const std::filesystem::path& file, World& world);

} // namespace engine
