#include "engine/game.h"

// Pretends to be built against an older engine.
extern "C" ENGINE_GAME_EXPORT int EngineGameApiVersion() {
    return engine::kGameApiVersion - 1;
}
extern "C" ENGINE_GAME_EXPORT engine::Game* EngineCreateGame() {
    return new engine::Game();
}
extern "C" ENGINE_GAME_EXPORT void EngineDestroyGame(engine::Game* game) {
    delete game;
}
