#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/asset_library.h"
#include "engine/audio.h"
#include "engine/game_module.h"
#include "engine/input.h"
#include "engine/physics.h"
#include "engine/project.h"
#include "engine/render_settings.h"
#include "engine/renderer.h"
#include "engine/script_runner.h"
#include "engine/speakers.h"
#include "engine/world.h"

#include "console.h"
#include "export_game.h"
#include "fly_camera.h"
#include "folder_dialog.h"
#include "game_build.h"
#include "game_input.h"
#include "history.h"

enum class Tool { Move, Rotate, Scale };
enum class Dialog {
    None,
    UnsavedChanges,
    SaveAs,
    ReplaceFiles,
    NewProject,
    OpenProject,
    NewScript,
    Export,
    Recover
};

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

// The Input panel waits for a key that should belong to an action.
struct InputListening {
    int action = -1;
    bool ready = false;
};

// Everything the editor's panels share.
struct Editor {
    // First, so that it is destroyed last and catches every message.
    Console console;
    engine::World world;
    // The order matters here: what comes last is destroyed first. The code of the
    // running scripts is inside the module.
    engine::GameModule module;
    engine::Input input;
    engine::Speakers speakers{[this](engine::AssetId file) { return library.ReadSound(file); }};
    bool withSound = false;   // automatic tests are silent
    int listeningTo = 0;      // a sound that the user is trying out; see Speakers::Play
    bool animateScene = false; // characters also move while nobody is playing
    std::unique_ptr<engine::Audio> audio;          // only while playing
    std::unique_ptr<engine::Physics> physics;      // only while playing
    std::unique_ptr<engine::ScriptRunner> scripts; // only while playing
    engine::Renderer renderer;
    engine::AssetLibrary library{renderer};
    engine::Picture scenePicture;
    engine::Picture gamePicture;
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
    bool showColliders = false; // of all objects, and not only of the selected one

    // Panels set this when they change the world. Once the mouse button or text
    // field is released, the change becomes one step to undo.
    bool edited = false;
    // The same for a material or the import settings of a model. The file is written
    // when the change is complete.
    std::optional<FileChange> fileEdit;
    History history;

    engine::Project project;
    std::filesystem::path projectFolder;
    std::string savedProject; // the settings as they were saved last
    std::optional<std::string> projectFileText; // exactly what is in the file
    bool projectFileBroken = false;
    bool saveSettings = true;
    double nextSettingsCheck = 0.0;
    std::filesystem::path recentProjectsFile;

    GameBuild build;
    std::filesystem::path gameLibrary;
    bool codeOutdated = false; // Build has something to do
    bool playAfterBuild = false;
    bool openFiles = true; // in other programs; automatic tests switch it off
    GameExport exporting;

    std::vector<ProjectFile> projectFiles;
    double nextProjectScan = 0.0;
    double nextAssetCheck = 0.0;

    std::filesystem::path sceneFile; // empty until a new scene gets a name
    std::string message;             // what happened last, shown in the menu bar

    bool playing = false;
    std::string sceneBeforePlay;
    GameInput gameInput;
    GameInput::Panel gamePanel; // how it was in the last frame
    engine::ControlReader readControl = engine::ReadControl;
    InputListening listening;

    Dialog dialog = Dialog::None;
    std::function<void(Editor&)> afterSaving; // what the user wanted to do
    std::string nameToSave;
    std::vector<FileToCopy> filesToCopy; // while asking whether to replace files
    std::string newName;                 // of a project or script
    std::string folderText;
    FolderDialog folderDialog;

    std::string panelToFront; // the panel to show on the next frame
    bool resetLayout = false;
    bool quit = false;
};

// Loads the library that was built last.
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
// Play builds the code first if it has changed.
void StartPlaying(Editor& editor);
void StopPlaying(Editor& editor);
