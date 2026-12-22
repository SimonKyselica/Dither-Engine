#pragma once

#include "editor.h"

// The files of the project. Double-click a scene to open it.
void DrawProjectPanel(Editor& editor);

// Reads the project folder again when it is time. New files appear by themselves.
void ScanProject(Editor& editor);

bool IsScene(const std::filesystem::path& file);
