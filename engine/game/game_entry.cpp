// Built into every game library. The editor looks up these plain C functions by
// name. They are extern "C" because C++ changes function names while compiling, and
// each compiler does that differently.

#include "engine/game_module.h"
#include "engine/script_type.h"

std::vector<engine::ScriptType>& engine::detail::GameScripts() {
    // Every REGISTER_SCRIPT adds to this list while the library is being loaded.
    static std::vector<engine::ScriptType> scripts;
    return scripts;
}

extern "C" ENGINE_GAME_EXPORT int EngineGameApiVersion() {
    return engine::kGameApiVersion;
}
extern "C" ENGINE_GAME_EXPORT bool EngineGameIsDebugBuild() {
    return engine::kIsDebugBuild;
}
extern "C" ENGINE_GAME_EXPORT const std::vector<engine::ScriptType>* EngineGameScripts() {
    return &engine::detail::GameScripts();
}
