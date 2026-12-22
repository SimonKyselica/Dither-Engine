#pragma once

#include "engine/math.h"

// Hides the mouse pointer and keeps it in place, so that the mouse can turn a
// camera without ever reaching the edge of the screen.
class MouseLock {
public:
    void Lock();
    void Unlock(); // the pointer comes back where it was
    bool IsLocked() const { return locked_; }

    // How far the mouse moved since the last frame, in pixels. Call once per
    // frame while the mouse is locked.
    engine::Vec2 TakeMovement();

private:
    bool locked_ = false;
    int ignoredFrames_ = 0;
    engine::Vec2 oldMouse_;
};
