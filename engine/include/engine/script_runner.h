#pragma once

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/api.h"
#include "engine/input.h"
#include "engine/script_type.h"
#include "engine/world.h"

namespace engine {

class Script;

// Runs the scripts of a world. It exists only while the game is being played.
class ScriptRunner {
public:
    // Everything must stay alive for as long as the runner.
    ENGINE_API ScriptRunner(World& world, Input& input, const std::vector<ScriptType>& types);
    ENGINE_API ~ScriptRunner();
    ScriptRunner(const ScriptRunner&) = delete;
    ScriptRunner& operator=(const ScriptRunner&) = delete;

    // Starts scripts that are new, and then updates all of them in the order in
    // which they started. Call once per frame.
    ENGINE_API void Update(float dt);

    // Calls OnInteract on the target, or on the nearest parent with a script.
    ENGINE_API void Interact(Entity target, Entity player);

    // Returns nullptr if the entity has no such script, or if it is not running.
    ENGINE_API Script* Find(Entity entity, std::string_view type) const;
    ENGINE_API std::vector<Script*> ScriptsOf(Entity entity) const;

private:
    struct Running {
        Entity entity = kNoEntity;
        std::string type;
        std::unique_ptr<Script> script; // empty if there is no code for it
        bool stopped = false;           // after an error
    };

    void StartNew();
    void CollectNew(const std::vector<Entity>& entities, std::vector<Running*>& added);
    void RemoveOld();
    bool IsKnown(Entity entity, const std::string& type) const;
    template <typename Function>
    void Call(Running& running, Function function);

    World& world_;
    Input& input_;
    const std::vector<ScriptType>& types_;
    std::vector<std::unique_ptr<Running>> running_;
    std::unordered_map<Entity, std::vector<Running*>> byEntity_;
    std::set<std::string> missing_; // so that each is mentioned only once
};

} // namespace engine
