// Reads the keyboard, mouse and gamepad with raylib.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "raylib.h"

#include "engine/input.h"

namespace engine {
namespace {

enum class Device { Key, MouseButton, MouseX, MouseY, Wheel, PadButton, Stick, StickUp, Trigger };

struct Control {
    std::string name;
    Device device;
    int code; // raylib's number
};

constexpr int kGamepad = 0;       // only the first one for now
constexpr float kDeadZone = 0.15f; // sticks never rest exactly in the middle

std::vector<Control> ListControls() {
    std::vector<Control> list;
    // raylib names keys after their place on an American keyboard. On a Slovak or
    // German one, "Y" is therefore the key that says Z.
    for (int letter = 0; letter < 26; ++letter) {
        list.push_back({std::string(1, static_cast<char>('A' + letter)), Device::Key,
                        KEY_A + letter});
    }
    for (int digit = 0; digit < 10; ++digit) {
        list.push_back({std::to_string(digit), Device::Key, KEY_ZERO + digit});
    }
    for (int number = 1; number <= 12; ++number) {
        list.push_back({"F" + std::to_string(number), Device::Key, KEY_F1 + number - 1});
    }
    const std::vector<Control> others = {
        {"Space", Device::Key, KEY_SPACE},
        {"Enter", Device::Key, KEY_ENTER},
        {"Escape", Device::Key, KEY_ESCAPE},
        {"Tab", Device::Key, KEY_TAB},
        {"Backspace", Device::Key, KEY_BACKSPACE},
        {"Delete", Device::Key, KEY_DELETE},
        {"Arrow up", Device::Key, KEY_UP},
        {"Arrow down", Device::Key, KEY_DOWN},
        {"Arrow left", Device::Key, KEY_LEFT},
        {"Arrow right", Device::Key, KEY_RIGHT},
        {"Left shift", Device::Key, KEY_LEFT_SHIFT},
        {"Left control", Device::Key, KEY_LEFT_CONTROL},
        {"Left alt", Device::Key, KEY_LEFT_ALT},
        {"Right shift", Device::Key, KEY_RIGHT_SHIFT},
        {"Right control", Device::Key, KEY_RIGHT_CONTROL},
        {"Right alt", Device::Key, KEY_RIGHT_ALT},
        {"Comma", Device::Key, KEY_COMMA},
        {"Period", Device::Key, KEY_PERIOD},
        {"Minus", Device::Key, KEY_MINUS},
        {"Equals", Device::Key, KEY_EQUAL},
        {"Left mouse button", Device::MouseButton, MOUSE_BUTTON_LEFT},
        {"Right mouse button", Device::MouseButton, MOUSE_BUTTON_RIGHT},
        {"Middle mouse button", Device::MouseButton, MOUSE_BUTTON_MIDDLE},
        {"Mouse X", Device::MouseX, 0},
        {"Mouse Y", Device::MouseY, 0},
        {"Mouse wheel", Device::Wheel, 0},
        // The names on an Xbox gamepad. On a PlayStation one, A is the cross.
        {"Gamepad A", Device::PadButton, GAMEPAD_BUTTON_RIGHT_FACE_DOWN},
        {"Gamepad B", Device::PadButton, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT},
        {"Gamepad X", Device::PadButton, GAMEPAD_BUTTON_RIGHT_FACE_LEFT},
        {"Gamepad Y", Device::PadButton, GAMEPAD_BUTTON_RIGHT_FACE_UP},
        {"Gamepad up", Device::PadButton, GAMEPAD_BUTTON_LEFT_FACE_UP},
        {"Gamepad down", Device::PadButton, GAMEPAD_BUTTON_LEFT_FACE_DOWN},
        {"Gamepad left", Device::PadButton, GAMEPAD_BUTTON_LEFT_FACE_LEFT},
        {"Gamepad right", Device::PadButton, GAMEPAD_BUTTON_LEFT_FACE_RIGHT},
        {"Left bumper", Device::PadButton, GAMEPAD_BUTTON_LEFT_TRIGGER_1},
        {"Right bumper", Device::PadButton, GAMEPAD_BUTTON_RIGHT_TRIGGER_1},
        {"Left stick button", Device::PadButton, GAMEPAD_BUTTON_LEFT_THUMB},
        {"Right stick button", Device::PadButton, GAMEPAD_BUTTON_RIGHT_THUMB},
        {"Gamepad select", Device::PadButton, GAMEPAD_BUTTON_MIDDLE_LEFT},
        {"Gamepad start", Device::PadButton, GAMEPAD_BUTTON_MIDDLE_RIGHT},
        {"Left stick X", Device::Stick, GAMEPAD_AXIS_LEFT_X},
        {"Left stick Y", Device::StickUp, GAMEPAD_AXIS_LEFT_Y},
        {"Right stick X", Device::Stick, GAMEPAD_AXIS_RIGHT_X},
        {"Right stick Y", Device::StickUp, GAMEPAD_AXIS_RIGHT_Y},
        {"Left trigger", Device::Trigger, GAMEPAD_AXIS_LEFT_TRIGGER},
        {"Right trigger", Device::Trigger, GAMEPAD_AXIS_RIGHT_TRIGGER},
    };
    list.insert(list.end(), others.begin(), others.end());
    return list;
}

const std::vector<Control>& Controls() {
    static const std::vector<Control> controls = ListControls();
    return controls;
}

float ReadStick(int axis) {
    const float value = GetGamepadAxisMovement(kGamepad, axis);
    const float size = std::max(std::abs(value) - kDeadZone, 0.0f) / (1.0f - kDeadZone);
    return std::copysign(std::min(size, 1.0f), value);
}

} // namespace

const std::vector<std::string>& ControlNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> list;
        for (const Control& control : Controls()) {
            list.push_back(control.name);
        }
        return list;
    }();
    return names;
}

std::optional<ControlId> FindControl(std::string_view name) {
    const auto& names = ControlNames();
    const auto found = std::find(names.begin(), names.end(), name);
    if (found == names.end()) {
        return std::nullopt;
    }
    return static_cast<ControlId>(found - names.begin());
}

ControlKind KindOfControl(ControlId control) {
    switch (Controls().at(static_cast<std::size_t>(control)).device) {
    case Device::Key:
        return ControlKind::Key;
    case Device::MouseButton:
        return ControlKind::MouseButton;
    case Device::MouseX:
    case Device::MouseY:
    case Device::Wheel:
        return ControlKind::MouseMovement;
    default:
        return ControlKind::Gamepad;
    }
}

float ReadControl(ControlId id) {
    const Control& control = Controls().at(static_cast<std::size_t>(id));
    const auto oneIf = [](bool pressed) { return pressed ? 1.0f : 0.0f; };
    switch (control.device) {
    case Device::Key:
        return oneIf(IsKeyDown(control.code));
    case Device::MouseButton:
        return oneIf(IsMouseButtonDown(control.code));
    case Device::MouseX:
        return GetMouseDelta().x;
    case Device::MouseY:
        return -GetMouseDelta().y; // up is positive, as for everything else
    case Device::Wheel:
        return GetMouseWheelMove();
    default:
        break;
    }
    if (!IsGamepadAvailable(kGamepad)) {
        return 0.0f;
    }
    switch (control.device) {
    case Device::PadButton:
        return oneIf(IsGamepadButtonDown(kGamepad, control.code));
    case Device::Stick:
        return ReadStick(control.code);
    case Device::StickUp:
        return -ReadStick(control.code);
    default: // a trigger goes from -1 to 1
        return std::clamp((GetGamepadAxisMovement(kGamepad, control.code) + 1.0f) / 2.0f, 0.0f,
                          1.0f);
    }
}

} // namespace engine
