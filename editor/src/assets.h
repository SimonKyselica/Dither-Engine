#pragma once

#include <filesystem>
#include <vector>

#include "editor.h"

// Everything the editor does with the files of a project, except scenes.

void OpenProject(Editor& editor, const std::filesystem::path& folder);

// Loads files again when another program has saved them, such as Blender. Call
// once per frame.
void UpdateAssets(Editor& editor);

// Shows a file in the Inspector.
void SelectFile(Editor& editor, engine::AssetId file);

// Copies files from anywhere on the computer into the project, together with
// everything they need. Asks before it replaces something.
void ImportFiles(Editor& editor, const std::vector<std::filesystem::path>& files);
void CopyFiles(Editor& editor); // after the question

// Writes editor.fileEdit to its file.
void FinishFileEdit(Editor& editor);

// Makes a material file from what an object looks like now, and uses it.
void NewMaterialFor(Editor& editor, engine::Entity entity);

// --- Prefabs. These can all be undone, but a new file stays in the project.

// Saves an object in a file of its own. The object becomes a copy of that file.
void MakePrefab(Editor& editor, engine::Entity entity);

// Moves the changes of a copy into the file, and so into all other copies.
void ApplyToPrefab(Editor& editor, engine::Entity copy);
