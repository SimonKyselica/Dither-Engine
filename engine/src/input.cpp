#include "engine/input.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "engine/log.h"

namespace engine {
namespace {

constexpr float kHeldFrom = 0.5f; // how far a stick must be moved to count as pressed

InputAction MakeAction(std::string name,
                       std::initializer_list<std::pair<std::string_view, float>> controls) {
    InputAction action{.name = std::move(name), .bindings = {}};
    for (const auto& [control, amount] : controls) {
        action.bindings.push_back({FindControl(control).value(), amount});
    }
    return action;
}

} // namespace

const Input::State& Input::StateOf(std::string_view action) const {
    static const State nothing;
    const auto found = std::find_if(actions.begin(), actions.end(),
                                    [action](const auto& a) { return a.name == action; });
    if (found == actions.end()) {
        if (!unknown_.contains(action)) {
            unknown_.emplace(action);
            LogWarning("There is no input action called \"" + std::string(action) +
                       "\". You can add it in the Input panel.");
        }
        return nothing;
    }
    const auto index = static_cast<std::size_t>(found - actions.begin());
    return index < states_.size() ? states_[index] : nothing;
}

float Input::Value(std::string_view action) const {
    return StateOf(action).value;
}

bool Input::Held(std::string_view action) const {
    return StateOf(action).held;
}

bool Input::Pressed(std::string_view action) const {
    const State& state = StateOf(action);
    return state.held && !state.heldBefore;
}

bool Input::Released(std::string_view action) const {
    const State& state = StateOf(action);
    return !state.held && state.heldBefore;
}

void Input::Update(const ControlReader& read, float dt) {
    states_.resize(actions.size());
    for (std::size_t i = 0; i < actions.size(); ++i) {
        float position = 0.0f; // keys, buttons and sticks
        float movement = 0.0f; // the mouse
        float most = 0.0f;
        for (const InputBinding& binding : actions[i].bindings) {
            const float value = read(binding.control) * binding.amount;
            if (KindOfControl(binding.control) == ControlKind::MouseMovement) {
                movement += dt > 0.0f ? value / dt : 0.0f;
            } else {
                position += value;
                most = std::max(most, std::abs(binding.amount));
            }
        }
        State& state = states_[i];
        state.heldBefore = state.held;
        // A key and a stick together are not faster than one of them.
        state.value = std::clamp(position, -most, most) + movement;
        state.held = std::abs(state.value) >= kHeldFrom;
    }
}

void Input::Reset() {
    states_.clear();
    unknown_.clear();
    mouseLocked_ = false;
}

std::vector<InputAction> DefaultInputActions() {
    // Looking around is in degrees per second. Mouse movement counts in pixels per
    // second, so there the amount is in degrees per pixel.
    return {
        MakeAction("Move right", {{"D", 1.0f}, {"A", -1.0f}, {"Left stick X", 1.0f}}),
        MakeAction("Move forward", {{"W", 1.0f}, {"S", -1.0f}, {"Left stick Y", 1.0f}}),
        MakeAction("Look right", {{"Mouse X", 0.12f}, {"Right stick X", 150.0f}}),
        MakeAction("Look up", {{"Mouse Y", 0.12f}, {"Right stick Y", 110.0f}}),
        MakeAction("Run", {{"Left shift", 1.0f}, {"Left stick button", 1.0f}}),
        MakeAction("Jump", {{"Space", 1.0f}, {"Gamepad A", 1.0f}}),
        MakeAction("Crouch", {{"Left control", 1.0f}, {"Gamepad B", 1.0f}}),
        MakeAction("Interact", {{"E", 1.0f}, {"Gamepad X", 1.0f}}),
        MakeAction("Fire", {{"Left mouse button", 1.0f}, {"Right trigger", 1.0f}}),
    };
}

} // namespace engine
