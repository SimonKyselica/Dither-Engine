#pragma once

#include "editor.h"

// Shows the selected entity or file. The fields come from component_types.cpp, so
// new components appear here without any work.
void DrawInspectorPanel(Editor& editor);

// Sky, ambient light and fog of the scene.
void DrawEnvironmentPanel(Editor& editor);
