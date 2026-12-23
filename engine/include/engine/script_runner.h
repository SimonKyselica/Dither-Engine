#pragma once

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/api.h"
#include "engine/audio.h"
#include "engine/input.h"
#include "engine/physics.h"
#include "engine/script_type.h"
#include "engine/world.h"

namespace engine {

class Script;

// Runs the scripts of a world. It exists only while the game is being played.
class ScriptRunner {
public:
    // Everything must stay alive for as long as the runner.
    ENGINE_API ScriptRunner(World& world, Input& input, Physics& physics, Audio& audio,
                            const std::vector<ScriptType>& types);
    ENGINE_API ~ScriptRunner();
    ScriptRunner(const ScriptRunner&) = delete;
    ScriptRunner& operator=(const ScriptRunner&) = delete;

    // Runs one frame of the game:
    //   1. Scripts that are new start.
    //   2. Physics moves everything, and triggers tell who came and went.
    //   3. All scripts are updated, in the order in which they started.
    // Scripts come last so that they see where everything is now. A camera would
    // tremble if physics moved the player after it.
    // After this, the program calls UpdateAnimations and Audio::Update.
    ENGINE_API void Update(float dt);

    // Calls OnInteract on the target, or on the nearest parent with a script.
    ENGINE_API void Interact(Entity target, Entity player);
    // The same for OnDamage.
    ENGINE_API void Damage(Entity target, float amount, Entity attacker);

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
    template <typename Function>
    void CallAll(Entity entity, Function function);
    Entity NearestWithScript(Entity entity) const;

    World& world_;
    Input& input_;
    Physics& physics_;
    Audio& audio_;
    const std::vector<ScriptType>& types_;
    std::vector<std::unique_ptr<Running>> running_;
    std::unordered_map<Entity, std::vector<Running*>> byEntity_;
    std::set<std::string> missing_; // so that each is mentioned only once
};

} // namespace engine
