#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "editor.h"

// Opening and making projects, their settings, and building their code.

// Opens a folder as the project, with its start scene, and builds its code if
// that is needed. Loses the current scene, so call it with AskToSaveBefore.
void OpenProject(Editor& editor, const std::filesystem::path& folder);

// Copies the template to a new folder. Returns false and shows why if it cannot.
bool MakeProject(Editor& editor, const std::string& name, const std::filesystem::path& folder);

// Beside the current project, but never inside the folder of the engine: that is a
// public Git repository, and nobody should publish their game by accident.
std::filesystem::path FolderForNewProjects(const Editor& editor);

// Whether a folder has a project file.
bool IsProject(const std::filesystem::path& folder);

// The projects that were opened before, the newest first.
std::vector<std::filesystem::path> RecentProjects(const Editor& editor);

// The scene that a game begins with, or an empty path if there are no scenes.
std::filesystem::path FirstScene(const Editor& editor);

// Saves changed settings and follows the build. Call once per frame.
void UpdateProject(Editor& editor);

// --- Code.

// Stops the game and builds the scripts in the background. Afterwards the new
// version is loaded, and the game starts if `play` is true.
void StartBuild(Editor& editor, bool play = false);

// Makes a game that runs without the editor, in the background. It contains the scenes
// as they are on the disk, so save them first.
void StartExport(Editor& editor, const std::filesystem::path& folder);

// Where the last export of this project went, or a folder inside the project's build
// folder, which Git ignores.
std::filesystem::path FolderForExport(const Editor& editor);

// Turns "red door" into "RedDoor", as classes are called.
std::string ScriptNameFrom(const std::string& text);

// Returns what is wrong with the name of a new script, or an empty text.
std::string ProblemWithScriptName(const Editor& editor, const std::string& name);

// Writes a .cpp file with an empty script and adds it to the selected object.
void MakeScript(Editor& editor, const std::string& name);

// Opens the file of a script in the program for .cpp files.
void OpenScriptFile(Editor& editor, const std::string& script);

// --- If a mistake in a script closes the whole editor while playing, the scene as
// it was before Play is still there the next time.
void KeepRecoveryCopy(const Editor& editor);
void RemoveRecoveryCopy(const Editor& editor);
void Recover(Editor& editor);
