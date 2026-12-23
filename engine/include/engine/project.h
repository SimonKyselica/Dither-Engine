#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/input.h"
#include "engine/render_settings.h"

namespace engine {

// Every project folder has a file with this name.
inline constexpr const char* kProjectFile = "project.json";

// How the window of an exported game looks. The editor does not use this for itself.
struct WindowSettings {
    bool fullscreen = true; // at the start; the player can change it
    int width = 960;        // of the window when it does not fill the screen
    int height = 720;
    AssetId icon = AssetId::None; // a picture of the project
};

// The settings that belong to a whole game and not to one scene.
struct Project {
    std::string name = "My game";
    std::string startScene; // such as "scenes/house.scene"
    WindowSettings window;
    RenderSettings look;
    std::vector<InputAction> input = DefaultInputActions();
};

ENGINE_API std::string ProjectToText(const Project& project);

// Settings that are not in the text keep their standard values. Returns false and
// changes nothing if this is no project file.
ENGINE_API bool ProjectFromText(std::string_view text, Project& project, std::string& error,
                                std::vector<std::string>& warnings);

} // namespace engine
