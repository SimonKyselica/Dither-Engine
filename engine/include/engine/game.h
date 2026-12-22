#pragma once

#include "engine/api.h"
#include "engine/log.h"
#include "engine/world.h"

namespace engine {

// Increase this when Game, World or a component changes shape. The editor then
// refuses game libraries built against the old version instead of crashing.
inline constexpr int kGameApiVersion = 4;

// The starting point of your game code.
class Game {
public:
    virtual ~Game() = default;

    // Called once when the game starts, which is every time you press Play.
    virtual void OnStart(World&) {}

    // Called every frame. dt is the time since the last frame, in seconds.
    virtual void OnUpdate(World&, float /*dt*/) {}
};

} // namespace engine

// Put this once in your game, after your Game class: ENGINE_GAME(MyGame)
//
// It creates three plain C functions that the editor looks up by name. They are
// extern "C" because C++ changes function names while compiling, and each
// compiler does that differently.
#define ENGINE_GAME(Type)                                                      \
    extern "C" ENGINE_GAME_EXPORT int EngineGameApiVersion() {                 \
        return engine::kGameApiVersion;                                        \
    }                                                                          \
    extern "C" ENGINE_GAME_EXPORT engine::Game* EngineCreateGame() {           \
        return new Type();                                                     \
    }                                                                          \
    extern "C" ENGINE_GAME_EXPORT void EngineDestroyGame(engine::Game* game) { \
        delete game;                                                           \
    }
