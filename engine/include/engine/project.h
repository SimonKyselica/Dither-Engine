#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"
#include "engine/input.h"
#include "engine/render_settings.h"

namespace engine {

// Every project folder has a file with this name.
inline constexpr const char* kProjectFile = "project.json";

// The settings that belong to a whole game and not to one scene.
struct Project {
    std::string name = "My game";
    std::string startScene; // such as "scenes/house.scene"
    RenderSettings look;
    std::vector<InputAction> input = DefaultInputActions();
};

ENGINE_API std::string ProjectToText(const Project& project);

// Settings that are not in the text keep their standard values. Returns false and
// changes nothing if this is no project file.
ENGINE_API bool ProjectFromText(std::string_view text, Project& project, std::string& error,
                                std::vector<std::string>& warnings);

} // namespace engine
