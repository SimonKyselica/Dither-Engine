#pragma once

#include <filesystem>
#include <string>

#include "engine/game_module.h"
#include "engine/render_settings.h"
#include "engine/renderer.h"
#include "engine/world.h"

#include "fly_camera.h"

// Everything the editor's panels share.
struct Editor {
    engine::World world;
    // Declared after the world, so it is destroyed first.
    engine::GameModule module;
    engine::Renderer renderer;
    engine::RenderSettings look;
    engine::RenderStats stats;
    FlyCamera camera{{.position = {2.4f, 1.8f, 5.3f}, .yaw = 20.0f, .pitch = -6.0f}};
    bool sceneHovered = false;
    engine::Entity selected = engine::kNoEntity;

    std::filesystem::path gameLibrary;
    std::string gameError;

    std::filesystem::path sceneFile;
    // Becomes true once the scene file has been opened. Until then, saving would
    // replace a file that the editor could not read.
    bool sceneOpened = false;
    std::string message; // what happened last, shown in the menu bar

    bool playing = false;
    std::string sceneBeforePlay;
};

void LoadGame(Editor& editor);

// Replaces the world with the scene file. Returns false and shows why on failure.
bool OpenScene(Editor& editor);
void SaveScene(Editor& editor);

// Play remembers the scene, and Stop brings it back. Whatever the game does in
// between never ends up in the scene file.
void StartPlaying(Editor& editor);
void StopPlaying(Editor& editor);
