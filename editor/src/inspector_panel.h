#pragma once

#include "editor.h"

// Shows the selected entity. The panel knows no component by name: it draws
// whatever component_types.cpp describes.
void DrawInspectorPanel(Editor& editor);

// Sky, ambient light and fog of the scene.
void DrawEnvironmentPanel(Editor& editor);
