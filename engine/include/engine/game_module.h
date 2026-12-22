#pragma once

#include <filesystem>
#include <string>

#include "engine/api.h"
#include "engine/game.h"

namespace engine {

// Loads a game library while the program is running, and can swap it for a
// newer build.
class GameModule {
public:
    GameModule() = default;
    ENGINE_API ~GameModule();
    GameModule(const GameModule&) = delete;
    GameModule& operator=(const GameModule&) = delete;

    // Unloads the current library, then loads this one. On failure it returns
    // false, explains why in `error`, and leaves nothing loaded.
    ENGINE_API bool Load(const std::filesystem::path& library, std::string& error);
    ENGINE_API void Unload();

    // Replaces the game object with a new one, so that every Play starts fresh.
    // Does nothing when nothing is loaded.
    ENGINE_API void RestartGame();

    // The running game, or nullptr when nothing is loaded.
    Game* GetGame() const { return game_; }

    // True when the library file has changed since the last Load.
    ENGINE_API bool HasNewBuild() const;

private:
    void* handle_ = nullptr;
    Game* game_ = nullptr;
    Game* (*create_)() = nullptr;
    void (*destroy_)(Game*) = nullptr;
    std::filesystem::path source_;
    std::filesystem::path loadedCopy_;
    std::filesystem::file_time_type sourceTime_{};
};

} // namespace engine
