#pragma once

#include "engine/renderer.h"

// Makes the meshes and textures that the test room scene refers to, with names
// such as "test/brick". They are made by code only until Blender import arrives
// in milestone 4. The room itself is in projects/sandbox/scenes.
void CreateTestAssets(engine::Renderer& renderer);
