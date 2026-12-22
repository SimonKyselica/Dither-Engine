#pragma once

#include "editor.h"

// Runs the game while playing. Call once per frame, before drawing.
void UpdateGame(Editor& editor, float dt);

// Draws the whole editor. Call between the start and end of an ImGui frame.
void DrawEditor(Editor& editor);
