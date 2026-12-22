#pragma once

#include "engine/render_settings.h"

// Switches every PS1 effect on or off at once.
void SetAllEffects(engine::RenderSettings& settings, bool enabled);

// Controls for each effect of the PS1 look.
void DrawLookPanel(engine::RenderSettings& settings);
