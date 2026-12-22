#pragma once

#include "editor.h"

// The scene as you edit it: fly around, click objects, and drag the handles.
void DrawScenePanel(Editor& editor);

// The game as the player sees it, through the scene's Camera.
void DrawGamePanel(Editor& editor);
