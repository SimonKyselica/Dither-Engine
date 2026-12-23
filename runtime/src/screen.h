#pragma once

#include <string>
#include <vector>

#include "engine/project.h"
#include "engine/renderer.h"

// The window of the game and everything that is drawn on it. All sizes are in real
// pixels, because high-resolution screens have several of them per point.

bool OpenWindow(const std::string& title, const engine::WindowSettings& settings);
void SwitchFullScreen(); // between the full screen and a window

// The part of the window that shows the game. The rest stays black.
struct PicturePlace {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};
PicturePlace PlacePicture(const engine::RenderSettings& look, int screenWidth, int screenHeight);
PicturePlace PlacePicture(const engine::RenderSettings& look); // in the window as it is now

void DrawPicture(const engine::Picture& picture, const PicturePlace& place);

// Lines of text in the middle. The first one is larger.
void DrawMessage(const std::vector<std::string>& lines);

// Tells the player why there is no game to see, until the window is closed.
void ShowProblem(const std::string& problem);
