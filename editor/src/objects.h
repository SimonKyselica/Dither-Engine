#pragma once

#include <optional>

#include "editor.h"

enum class NewObject {
    Empty, Cube, Sphere, Cylinder, Floor, PointLight, DirectionalLight, Camera
};

// Adds an object and selects it. Without a parent, it appears in front of the
// Scene view.
void CreateObject(Editor& editor, NewObject kind, engine::Entity parent = engine::kNoEntity);

void DuplicateSelected(Editor& editor);
void DeleteSelected(Editor& editor);

// Moves the Scene view so that the selected object fills a good part of it.
void LookAtSelected(Editor& editor);

// The box around an object and everything below it, or nothing if it has no
// visible parts.
std::optional<engine::Bounds> VisibleBounds(Editor& editor, engine::Entity entity);

// Menu items for all kinds of new objects.
void DrawCreateMenu(Editor& editor, engine::Entity parent);

// Keys that work in both the Scene and the Hierarchy. Call inside the panel.
void HandleObjectKeys(Editor& editor);
