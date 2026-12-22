#pragma once

#include <string>
#include <vector>

#include "engine/component_types.h"

#include "editor.h"

// Draws the fields that component_types.cpp describes. The Inspector uses this
// for components, materials and import settings alike.

// Turns a name from the code into a label: "fogStart" becomes "Fog start".
std::string Label(const std::string& name);

// Returns true if the user changed something. Fields that differ from `original`
// get another colour, and a right-click brings the original value back.
bool DrawFields(Editor& editor, const std::vector<engine::Field>& fields, void* object,
                const void* original = nullptr);
