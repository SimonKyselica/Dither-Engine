#pragma once

#include "editor.h"

// The files of the project. They can be dragged into the Scene. An object that is
// dropped here becomes a prefab.
void DrawProjectPanel(Editor& editor);

// Reads the project folder again when it is time. New files appear by themselves.
void ScanProject(Editor& editor);

bool IsScene(const std::filesystem::path& file);

// Opens a file with the program that the computer uses for it.
void OpenInOwnProgram(const std::filesystem::path& file);
