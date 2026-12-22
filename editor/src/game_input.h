#pragma once

#include "engine/input.h"

#include "mouse_lock.h"

// While playing, the editor and the game share one keyboard and one mouse. This
// decides who gets them: the game, as long as its panel is in use.
class GameInput {
public:
    // What the Game panel looked like in the last frame.
    struct Panel {
        bool focused = false; // it is the panel that was clicked last
        bool hovered = false; // the mouse is over the picture
        bool clicked = false;
    };

    // Call once per frame, before the scripts run.
    void Update(engine::Input& input, const engine::ControlReader& read, bool playing, Panel panel,
                float dt);

    bool HasKeyboard() const { return active_; }
    bool HasMouse() const { return mouse_.IsLocked(); }
    // The game wants the mouse, but the user pressed Escape to use the editor.
    bool IsPaused() const { return released_; }

private:
    MouseLock mouse_;
    bool active_ = false;
    bool released_ = false;
};
