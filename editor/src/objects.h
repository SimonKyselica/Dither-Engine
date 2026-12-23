#pragma once

#include <optional>

#include "editor.h"

enum class NewObject {
    Empty, Cube, Sphere, Cylinder, Floor, PointLight, DirectionalLight, Camera, Character, Trigger,
    Sound
};

// Adds an object and selects it. Without a parent, it appears in front of the
// Scene view.
void CreateObject(Editor& editor, NewObject kind, engine::Entity parent = engine::kNoEntity);

// Adds a copy of a model or prefab, or an object that plays a sound, and selects it.
// Without a position, it appears in front of the Scene view, or in the middle of its
// parent.
void AddToScene(Editor& editor, engine::AssetId file, engine::Entity parent = engine::kNoEntity,
                std::optional<engine::Vec3> position = std::nullopt);

// Gives an object a material or a picture.
void SetMaterialOf(Editor& editor, engine::Entity entity, engine::AssetId material);

// Gives the object's Collider the size of its mesh. The shape stays as it is.
void FitCollider(Editor& editor, engine::Entity entity);

// A click on one part of a model selects the whole model first. The next click
// selects the part.
engine::Entity WhatToSelect(Editor& editor, engine::Entity clicked);

// All animations go back to their first moment.
void RestartAnimations(Editor& editor);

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
