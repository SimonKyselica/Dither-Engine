#pragma once

#include "engine/camera_view.h"
#include "engine/renderer.h"
#include "engine/world.h"

// Fills the world with a small hall and a long corridor, for trying out the
// renderer. It is made by code only until Blender import arrives in milestone 4.
void BuildTestRoom(engine::World& world, engine::Renderer& renderer);

// A good place to start looking at the room.
engine::CameraView TestRoomCamera();
