#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"

namespace engine {

// Game code never asks for a key. It asks for an action such as "Jump", and the
// project decides which keys, buttons and sticks belong to it. This way one line
// of code works for keyboard and gamepad, and players can change the keys later.
//
//   if (input().Pressed("Jump")) ...
//   position.x += input().Value("Move right") * speed * dt;

// Something to press or move, as its position in ControlNames().
using ControlId = int;

// One control of an action, and what it adds to the value of the action.
// "Move right" has D with 1 and A with -1, for example.
struct InputBinding {
    ControlId control = 0;
    float amount = 1.0f;
    bool operator==(const InputBinding&) const = default;
};

struct InputAction {
    std::string name;
    std::vector<InputBinding> bindings;
    bool operator==(const InputAction&) const = default;
};

// Tells how far a control is pressed or moved now: 0 or 1 for keys, -1 to 1 for
// sticks, and the distance since the last frame for the mouse.
using ControlReader = std::function<float(ControlId)>;

class Input {
public:
    std::vector<InputAction> actions;

    // --- For game code.

    // 1 while a key is held, and anything from -1 to 1 for sticks. Mouse movement
    // counts in pixels per second. Multiply it by dt like every other speed.
    ENGINE_API float Value(std::string_view action) const;

    ENGINE_API bool Held(std::string_view action) const;     // is it down?
    ENGINE_API bool Pressed(std::string_view action) const;  // did it go down just now?
    ENGINE_API bool Released(std::string_view action) const; // did it go up just now?

    // Hides the mouse pointer and keeps it in place, for games in which the mouse
    // turns the camera.
    void LockMouse(bool lock) { mouseLocked_ = lock; }
    bool IsMouseLocked() const { return mouseLocked_; }

    // --- For the program that runs the game.

    // Call once per frame, before the scripts.
    ENGINE_API void Update(const ControlReader& read, float dt);

    // Forgets what is pressed, for a new start of the game.
    ENGINE_API void Reset();

private:
    struct State {
        float value = 0.0f;
        bool held = false;
        bool heldBefore = false;
    };
    const State& StateOf(std::string_view action) const;

    std::vector<State> states_; // in the same order as the actions
    bool mouseLocked_ = false;
    mutable std::set<std::string, std::less<>> unknown_; // already mentioned in the Console
};

// Every control that exists: "W", "Space", "Left mouse button", "Left stick X"...
// The names are also used in project files.
ENGINE_API const std::vector<std::string>& ControlNames();
ENGINE_API std::optional<ControlId> FindControl(std::string_view name);

enum class ControlKind { Key, MouseButton, MouseMovement, Gamepad };
ENGINE_API ControlKind KindOfControl(ControlId control);

// Reads the real keyboard, mouse and first gamepad. This is a ControlReader.
ENGINE_API float ReadControl(ControlId control);

// What a new project begins with: walking, looking around, jumping and so on.
ENGINE_API std::vector<InputAction> DefaultInputActions();

} // namespace engine
