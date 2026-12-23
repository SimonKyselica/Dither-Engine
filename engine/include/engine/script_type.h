#pragma once

#include <memory>
#include <string>
#include <vector>

#include "engine/api.h"
#include "engine/component_types.h"
#include "engine/components.h"

namespace engine {

class Script;

// What REGISTER_SCRIPT tells the engine about a script class.
struct ScriptType {
    std::string name;
    std::string file; // the .cpp file it is in

    // Read and change a running script. The object is a Script*.
    std::vector<Field> fields;
    // Read and change a saved script. The object is a ScriptSlot*. Values that
    // are not in the slot are the ones from the code.
    std::vector<Field> savedFields;

    std::unique_ptr<Script> (*create)() = nullptr;
};

// Fills in savedFields. This makes one script to see which values the code has.
ENGINE_API void DescribeSavedFields(ScriptType& type);

// Makes a list of scripts ready for ScriptRunner: sorts it by name and fills in all
// savedFields. Returns false and explains why if something is wrong with a script.
ENGINE_API bool PrepareScripts(std::vector<ScriptType>& scripts, std::string& error);

// Gives a new script its saved values. Returns what was wrong with them.
ENGINE_API std::vector<std::string> ApplySavedValues(const ScriptType& type,
                                                     const ScriptSlot& slot, Script& script);

namespace detail {
// The scripts of one game library. It is defined in engine/game/game_entry.cpp,
// which is built into every game.
std::vector<ScriptType>& GameScripts();
} // namespace detail

} // namespace engine
