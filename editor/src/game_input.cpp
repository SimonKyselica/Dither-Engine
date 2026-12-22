#include "game_input.h"

#include "imgui.h"
#include "raylib.h"

using engine::ControlId;
using engine::ControlKind;

void GameInput::Update(engine::Input& input, const engine::ControlReader& read, bool playing,
                       Panel panel, float dt) {
    const bool wantsMouse = playing && input.IsMouseLocked();
    if (!wantsMouse || panel.clicked) {
        released_ = false;
    }
    if (mouse_.IsLocked() && (IsKeyPressed(KEY_ESCAPE) || !IsWindowFocused())) {
        released_ = true;
    }
    active_ = playing && panel.focused && !released_ && !ImGui::GetIO().WantTextInput;
    if (wantsMouse && active_) {
        mouse_.Lock();
    } else {
        mouse_.Unlock();
    }
    if (!playing) {
        return;
    }

    const engine::Vec2 moved = mouse_.IsLocked() ? mouse_.TakeMovement() : engine::Vec2{};
    // The first frames after locking contain a jump, which TakeMovement leaves out.
    const bool jumps = mouse_.IsLocked() && moved == engine::Vec2{};
    input.Update(
        [&](ControlId control) {
            const ControlKind kind = engine::KindOfControl(control);
            const bool isMouse =
                kind == ControlKind::MouseButton || kind == ControlKind::MouseMovement;
            if (!active_ || (isMouse && !mouse_.IsLocked() && !panel.hovered) ||
                (kind == ControlKind::MouseMovement && jumps)) {
                return 0.0f;
            }
            return read(control);
        },
        dt);
}
