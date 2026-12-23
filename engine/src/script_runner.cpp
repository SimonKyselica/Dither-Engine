#include "engine/script_runner.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "engine/log.h"
#include "engine/script.h"

namespace engine {

ScriptRunner::ScriptRunner(World& world, Input& input, Physics& physics, Audio& audio,
                           const std::vector<ScriptType>& types)
    : world_(world), input_(input), physics_(physics), audio_(audio), types_(types) {}

ScriptRunner::~ScriptRunner() {
    // In this order, because a destructor of a script can still ask for others.
    byEntity_.clear();
    running_.clear();
}

// A mistake in one script must not close the whole editor. (This catches C++
// exceptions, but nothing can catch a real crash such as using a null pointer.)
template <typename Function>
void ScriptRunner::Call(Running& running, Function function) {
    if (!running.script || running.stopped || !world_.IsValid(running.entity)) {
        return;
    }
    std::string problem;
    try {
        function(*running.script);
        return;
    } catch (const std::exception& error) {
        problem = error.what();
    } catch (...) {
        problem = "unknown error";
    }
    running.stopped = true;
    const std::string name =
        world_.IsValid(running.entity) ? world_.Get<Name>(running.entity).value + ": " : "";
    LogError(name + "the script " + running.type + " was stopped by an error: " + problem);
}

template <typename Function>
void ScriptRunner::CallAll(Entity entity, Function function) {
    if (const auto found = byEntity_.find(entity); found != byEntity_.end()) {
        for (Running* running : std::vector<Running*>(found->second)) {
            Call(*running, function);
        }
    }
}

void ScriptRunner::Update(float dt) {
    StartNew();
    for (const auto& [trigger, other, entered] : physics_.Update(dt)) {
        const auto tell = [this, entered = entered](Entity listener, Entity who) {
            CallAll(listener, [&](Script& script) {
                entered ? script.OnTriggerEnter(who) : script.OnTriggerExit(who);
            });
        };
        tell(trigger, other);
        tell(other, trigger);
    }
    // Scripts may add and destroy entities in here. New scripts wait for the next
    // frame, so the list stays the same.
    for (const auto& running : running_) {
        Call(*running, [dt](Script& script) { script.OnUpdate(dt); });
    }
    RemoveOld();
}

Entity ScriptRunner::NearestWithScript(Entity entity) const {
    while (world_.IsValid(entity)) {
        if (byEntity_.contains(entity)) {
            return entity;
        }
        entity = world_.Parent(entity);
    }
    return kNoEntity;
}

void ScriptRunner::Interact(Entity target, Entity player) {
    CallAll(NearestWithScript(target), [player](Script& script) { script.OnInteract(player); });
}

void ScriptRunner::Damage(Entity target, float amount, Entity attacker) {
    CallAll(NearestWithScript(target),
            [amount, attacker](Script& script) { script.OnDamage(amount, attacker); });
}

Script* ScriptRunner::Find(Entity entity, std::string_view type) const {
    if (const auto found = byEntity_.find(entity); found != byEntity_.end()) {
        for (const Running* running : found->second) {
            if (running->type == type) {
                return running->script.get();
            }
        }
    }
    return nullptr;
}

std::vector<Script*> ScriptRunner::ScriptsOf(Entity entity) const {
    std::vector<Script*> scripts;
    if (const auto found = byEntity_.find(entity); found != byEntity_.end()) {
        for (const Running* running : found->second) {
            if (running->script) {
                scripts.push_back(running->script.get());
            }
        }
    }
    return scripts;
}

bool ScriptRunner::IsKnown(Entity entity, const std::string& type) const {
    const auto found = byEntity_.find(entity);
    return found != byEntity_.end() &&
           std::any_of(found->second.begin(), found->second.end(),
                       [&type](const Running* running) { return running->type == type; });
}

void ScriptRunner::StartNew() {
    bool any = false;
    for (auto [entity, scripts] : world_.View<Scripts>().each()) {
        for (const ScriptSlot& slot : scripts.list) {
            any = any || !IsKnown(entity, slot.type);
        }
    }
    if (!any) {
        return;
    }
    // All new scripts exist before the first one starts, so they can find each
    // other. They start in the order of the Hierarchy.
    std::vector<Running*> added;
    CollectNew(world_.Roots(), added);
    for (Running* running : added) {
        Call(*running, [](Script& script) { script.OnStart(); });
    }
}

void ScriptRunner::CollectNew(const std::vector<Entity>& entities, std::vector<Running*>& added) {
    for (const Entity entity : entities) {
        if (const Scripts* scripts = world_.TryGet<Scripts>(entity)) {
            for (const ScriptSlot& slot : scripts->list) {
                if (IsKnown(entity, slot.type)) {
                    continue;
                }
                auto running = std::make_unique<Running>();
                running->entity = entity;
                running->type = slot.type;
                const auto type = std::find_if(types_.begin(), types_.end(), [&](const auto& t) {
                    return t.name == slot.type;
                });
                if (type != types_.end()) {
                    running->script = type->create();
                    Script& script = *running->script;
                    script.world_ = &world_;
                    script.input_ = &input_;
                    script.physics_ = &physics_;
                    script.audio_ = &audio_;
                    script.runner_ = this;
                    script.entity_ = entity;
                    for (const std::string& problem : ApplySavedValues(*type, slot, script)) {
                        LogWarning(world_.Get<Name>(entity).value + ": " + problem);
                    }
                    added.push_back(running.get());
                } else if (missing_.insert(slot.type).second) {
                    LogWarning(world_.Get<Name>(entity).value + ": the game code has no script " +
                               "called " + slot.type + ".");
                }
                byEntity_[entity].push_back(running.get());
                running_.push_back(std::move(running));
            }
        }
        CollectNew(world_.Children(entity), added);
    }
}

void ScriptRunner::RemoveOld() {
    const auto isOld = [this](const std::unique_ptr<Running>& running) {
        Scripts* scripts = world_.IsValid(running->entity)
                               ? world_.TryGet<Scripts>(running->entity)
                               : nullptr;
        return !scripts || !scripts->Find(running->type);
    };
    if (std::none_of(running_.begin(), running_.end(), isOld)) {
        return;
    }
    // Keep them until the lists are correct again: a destructor of a script can
    // still ask for other scripts.
    std::vector<std::unique_ptr<Running>> old;
    for (auto& running : running_) {
        if (isOld(running)) {
            old.push_back(std::move(running));
        }
    }
    std::erase(running_, nullptr);
    byEntity_.clear();
    for (const auto& running : running_) {
        byEntity_[running->entity].push_back(running.get());
    }
}

} // namespace engine
