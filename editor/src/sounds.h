#pragma once

#include "editor.h"

// Trying out sounds while nobody is playing the game.

// A button that plays a sound, or stops it again.
void DrawListenButton(Editor& editor, engine::AssetId sound, const engine::Voice& voice = {});

void Listen(Editor& editor, engine::AssetId sound, const engine::Voice& voice = {});
void StopListening(Editor& editor);
