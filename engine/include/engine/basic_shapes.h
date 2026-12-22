#pragma once

#include "engine/api.h"
#include "engine/renderer.h"

namespace engine {

// Loads the shapes that every project has: "basic/cube", "basic/sphere",
// "basic/cylinder" (all 1 unit in size) and "basic/plane" (10 by 10 units).
ENGINE_API void LoadBasicShapes(Renderer& renderer);

} // namespace engine
