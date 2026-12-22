#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "engine/asset_library.h"
#include "engine/game_module.h"
#include "engine/render_settings.h"
#include "engine/renderer.h"
#include "engine/world.h"

#include "console.h"
#include "fly_camera.h"
#include "history.h"

enum class Tool { Move, Rotate, Scale };
enum class Dialog { None, UnsavedChanges, SaveAs, ReplaceFiles };

// A file or folder in the Project panel.
struct ProjectFile {
    std::filesystem::path path;
    bool folder = false;
    std::vector<ProjectFile> children;
};

struct FileToCopy {
    std::filesystem::path from;
    std::filesystem::path to;
};

// Everything the editor's panels share.
struct Editor {
    // First, so that it is destroyed last and catches every message.
    Console console;
    engine::World world;
    // Declared after the world, so it is destroyed first.
    engine::GameModule module;
    engine::Renderer renderer;
    engine::AssetLibrary library{renderer};
    engine::Picture scenePicture;
    engine::Picture gamePicture;
    engine::RenderSettings look;
    engine::RenderStats stats;
    FlyCamera camera{{.position = {2.4f, 1.8f, 5.3f}, .yaw = 20.0f, .pitch = -6.0f}};
    bool sceneHovered = false;

    engine::Entity selected = engine::kNoEntity;
    bool revealSelected = false; // open the Hierarchy until the selection shows
    // A file that the Inspector shows while no object is selected.
    engine::AssetId selectedFile = engine::AssetId::None;
    Tool tool = Tool::Move;
    bool localAxes = false;
    bool snap = false;

    // Panels set this when they change the world. Once the mouse button or text
    // field is released, the change becomes one step to undo.
    bool edited = false;
    // The same for a material or the import settings of a model. The file is written
    // when the change is complete.
    std::optional<FileChange> fileEdit;
    History history;

    std::filesystem::path gameLibrary;
    std::filesystem::path projectFolder;
    std::vector<ProjectFile> projectFiles;
    double nextProjectScan = 0.0;
    double nextAssetCheck = 0.0;

    std::filesystem::path sceneFile; // empty until a new scene gets a name
    std::string message;             // what happened last, shown in the menu bar

    bool playing = false;
    std::string sceneBeforePlay;

    Dialog dialog = Dialog::None;
    std::function<void(Editor&)> afterSaving; // what the user wanted to do
    std::string nameToSave;
    std::vector<FileToCopy> filesToCopy; // while asking whether to replace files

    std::string panelToFront; // the panel to show on the next frame
    bool resetLayout = false;
    bool quit = false;
};

bool LoadGame(Editor& editor);

// Shows a problem in the menu bar and the Console.
void ShowError(Editor& editor, const std::string& error);

// --- Scenes. A scene that cannot be opened leaves everything as it was.
bool OpenScene(Editor& editor, const std::filesystem::path& file);
void NewScene(Editor& editor);
void RevertToSavedScene(Editor& editor); // can be undone

// Returns false if nothing was saved. A scene without a name opens a dialog.
bool SaveScene(Editor& editor);
bool SaveSceneAs(Editor& editor, const std::filesystem::path& file);

// Does something that would lose the current scene, such as opening another one.
// Asks first if there are unsaved changes.
void AskToSaveBefore(Editor& editor, std::function<void(Editor&)> action);

// --- Undo and redo.
void CommitEdits(Editor& editor);
void Undo(Editor& editor);
void Redo(Editor& editor);

// --- Play remembers the scene, and Stop brings it back. Whatever the game does
// in between never ends up in the scene file.
void StartPlaying(Editor& editor);
void StopPlaying(Editor& editor);
