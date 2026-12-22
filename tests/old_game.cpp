#include "engine/game_module.h"

// Pretends to be built against an older engine.
extern "C" ENGINE_GAME_EXPORT int EngineGameApiVersion() {
    return engine::kGameApiVersion - 1;
}
