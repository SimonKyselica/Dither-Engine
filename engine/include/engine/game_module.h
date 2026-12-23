#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"
#include "engine/script_type.h"

namespace engine {

// Increase this when World, Script, a component or anything else that game code
// uses changes shape. The editor then refuses game libraries built against the old
// version instead of crashing.
inline constexpr int kGameApiVersion = 8;

// On Windows, std::string and std::vector have another shape in Debug builds, so
// the game must be built in the same way as the editor.
#if defined(NDEBUG)
inline constexpr bool kIsDebugBuild = false;
#else
inline constexpr bool kIsDebugBuild = true;
#endif

// Loads a game library while the program is running, and can swap it for a newer
// build. Stop all scripts before that, because their code is inside the library.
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
    bool IsLoaded() const { return handle_ != nullptr; }

    // The scripts of the game, sorted by name.
    const std::vector<ScriptType>& Scripts() const { return scripts_; }

    // Returns nullptr when there is no such script.
    ENGINE_API const ScriptType* FindScript(std::string_view name) const;

    // True when the library file has changed since the last Load.
    ENGINE_API bool HasNewBuild() const;

private:
    void* handle_ = nullptr;
    std::vector<ScriptType> scripts_;
    std::filesystem::path source_;
    std::filesystem::path loadedCopy_;
    std::filesystem::file_time_type sourceTime_{};
};

} // namespace engine
