#pragma once

// Everything you need to write gameplay code.

#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "engine/audio.h"
#include "engine/input.h"
#include "engine/log.h"
#include "engine/physics.h"
#include "engine/prefab.h"
#include "engine/script_runner.h"
#include "engine/script_type.h"
#include "engine/world.h"

namespace engine {

// Gameplay code that belongs to an entity. Write a class like this in the
// project's scripts folder, press Build, and add it to an object in the Inspector:
//
//   class Spin : public Script {
//   public:
//       float speed = 90.0f; // degrees per second
//
//       void OnUpdate(float dt) override { transform().rotation.y += speed * dt; }
//   };
//   REGISTER_SCRIPT(Spin, speed);
//
// The functions below work from OnStart on, but not in a constructor: at that time
// the script does not know its entity yet.
class Script {
public:
    virtual ~Script() = default;
    Script(const Script&) = delete;
    Script& operator=(const Script&) = delete;

    // Called once, before the first OnUpdate.
    virtual void OnStart() {}

    // Called every frame. dt is the time since the last frame, in seconds.
    // Multiply speeds by it, so the game is equally fast on every computer.
    virtual void OnUpdate(float /*dt*/) {}

    // Called when another script calls Interact on this entity.
    virtual void OnInteract(Entity /*player*/) {}

    // Called when another script calls Damage on this entity.
    virtual void OnDamage(float /*amount*/, Entity /*attacker*/) {}

    // Called when a character or rigid body goes into a trigger, and when it leaves.
    // Both sides are told: the scripts of the trigger, and those of the visitor. A
    // visitor that was destroyed inside leaves too, so check world().IsValid(other).
    virtual void OnTriggerEnter(Entity /*other*/) {}
    virtual void OnTriggerExit(Entity /*other*/) {}

protected:
    Script() = default;

    Entity entity() const { return entity_; }
    World& world() const { return *world_; }
    Input& input() const { return *input_; }
    Physics& physics() const { return *physics_; }
    Audio& audio() const { return *audio_; }
    Transform& transform() const { return world_->Get<Transform>(entity_); }

    // A component of this entity, or nullptr: TryGet<Light>()
    template <Component T>
    T* TryGet() const {
        return world_->TryGet<T>(entity_);
    }

    // The running script of another entity, or nullptr:
    //   if (Door* door = FindScript<Door>(world().Find("Left door")))
    template <typename T>
    T* FindScript(Entity other) const {
        for (Script* script : runner_->ScriptsOf(other)) {
            if (T* found = dynamic_cast<T*>(script)) {
                return found;
            }
        }
        return nullptr;
    }

    // Calls OnInteract on the scripts of another entity. If it has none, its
    // parent is asked, so it does not matter which part of a door you look at.
    void Interact(Entity target) const { runner_->Interact(target, entity_); }

    // Calls OnDamage in the same way, for shots, bites, traps and so on.
    void Damage(Entity target, float amount) const { runner_->Damage(target, amount, entity_); }

    // Plays a sound file once, from where this entity is:
    //   PlaySound("sounds/step.wav", {.volume = 0.5f});
    void PlaySound(std::string_view file, const SoundOptions& options = {}) const {
        audio_->Play(Asset(file), entity_, options);
    }

private:
    friend class ScriptRunner;
    World* world_ = nullptr;
    Input* input_ = nullptr;
    Physics* physics_ = nullptr;
    Audio* audio_ = nullptr;
    ScriptRunner* runner_ = nullptr;
    Entity entity_ = kNoEntity;
};

namespace detail {

template <typename T>
constexpr FieldKind KindOfScriptValue() {
    if constexpr (std::is_same_v<T, bool>) {
        return FieldKind::Bool;
    } else if constexpr (std::is_same_v<T, float>) {
        return FieldKind::Float;
    } else if constexpr (std::is_same_v<T, int>) {
        return FieldKind::Integer;
    } else if constexpr (std::is_same_v<T, std::string>) {
        return FieldKind::Text;
    } else {
        return FieldKind::Vector;
    }
}

template <typename T>
constexpr bool kIsScriptValue =
    std::is_same_v<T, bool> || std::is_same_v<T, int> || std::is_same_v<T, float> ||
    std::is_same_v<T, std::string> || std::is_same_v<T, Vec3>;

// `Owner` differs from `Type` when the variable belongs to a base class.
template <typename Type, typename Owner, typename Member>
Field DescribeScriptValue(const char* name, Member Owner::*member) {
    static_assert(kIsScriptValue<Member>,
                  "REGISTER_SCRIPT can show bool, int, float, std::string and Vec3. Leave "
                  "other variables out of the list.");
    Field field;
    if constexpr (kIsScriptValue<Member>) { // otherwise one message is enough
        field.name = name;
        field.kind = KindOfScriptValue<Member>();
        field.get = [member](const void* script) -> FieldValue {
            return static_cast<const Type*>(static_cast<const Script*>(script))->*member;
        };
        field.set = [member](void* script, const FieldValue& value) {
            static_cast<Type*>(static_cast<Script*>(script))->*member = std::get<Member>(value);
        };
    }
    return field;
}

template <typename Type>
bool AddScript(const char* name, const char* file, std::vector<Field> fields) {
    static_assert(std::is_base_of_v<Script, Type>,
                  "The class must begin like this: class Name : public Script");
    static_assert(std::is_default_constructible_v<Type>,
                  "A script needs a constructor without parameters.");
    ScriptType type;
    type.name = name;
    type.file = file;
    type.fields = std::move(fields);
    type.create = []() -> std::unique_ptr<Script> { return std::make_unique<Type>(); };
    GameScripts().push_back(std::move(type));
    return true;
}

} // namespace detail
} // namespace engine

// Makes a script known to the editor. The variables after the class name appear in
// the Inspector and are saved in the scene. They must be public:
//   REGISTER_SCRIPT(Door, openAngle, speed);
#define REGISTER_SCRIPT(Type, ...)                                                 \
    [[maybe_unused]] static const bool ENGINE_JOIN(engineScriptOnLine, __LINE__) = \
        engine::detail::AddScript<Type>(                                           \
            #Type, ENGINE_SCRIPT_FILE, {__VA_OPT__(ENGINE_FOR_EACH(ENGINE_SCRIPT_VALUE, Type, __VA_ARGS__))})

// The editor opens this file. Players must not find the folders of your computer in the
// game, so an exported one leaves it out.
#if defined(ENGINE_STATIC)
    #define ENGINE_SCRIPT_FILE ""
#else
    #define ENGINE_SCRIPT_FILE __FILE__
#endif

#define ENGINE_SCRIPT_VALUE(Type, name) \
    engine::detail::DescribeScriptValue<Type>(#name, &Type::name),

#define ENGINE_JOIN(a, b) ENGINE_JOIN_AGAIN(a, b)
#define ENGINE_JOIN_AGAIN(a, b) a##b

// ENGINE_FOR_EACH(macro, x, a, b, c) becomes macro(x, a) macro(x, b) macro(x, c).
// A macro cannot call itself, so each EXPAND makes the compiler look at the result
// again and replace one more item. This is enough for 256 of them.
#define ENGINE_FOR_EACH(macro, x, ...) ENGINE_EXPAND(ENGINE_NEXT(macro, x, __VA_ARGS__))
#define ENGINE_NEXT(macro, x, first, ...) \
    macro(x, first) __VA_OPT__(ENGINE_NEXT_LATER ENGINE_BRACKETS(macro, x, __VA_ARGS__))
#define ENGINE_NEXT_LATER() ENGINE_NEXT
#define ENGINE_BRACKETS ()
#define ENGINE_EXPAND(...) ENGINE_EXPAND3(ENGINE_EXPAND3(ENGINE_EXPAND3(ENGINE_EXPAND3(__VA_ARGS__))))
#define ENGINE_EXPAND3(...) ENGINE_EXPAND2(ENGINE_EXPAND2(ENGINE_EXPAND2(ENGINE_EXPAND2(__VA_ARGS__))))
#define ENGINE_EXPAND2(...) ENGINE_EXPAND1(ENGINE_EXPAND1(ENGINE_EXPAND1(ENGINE_EXPAND1(__VA_ARGS__))))
#define ENGINE_EXPAND1(...) ENGINE_EXPAND0(ENGINE_EXPAND0(ENGINE_EXPAND0(ENGINE_EXPAND0(__VA_ARGS__))))
#define ENGINE_EXPAND0(...) __VA_ARGS__
