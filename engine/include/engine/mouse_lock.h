#pragma once

#include "engine/api.h"
#include "engine/math.h"

namespace engine {

// Hides the mouse pointer and keeps it in place, so that the mouse can turn a
// camera without ever reaching the edge of the screen. For the program that runs the
// game. Scripts call input().LockMouse(true) instead.
class MouseLock {
public:
    ENGINE_API void Lock();
    ENGINE_API void Unlock(); // the pointer comes back where it was
    bool IsLocked() const { return locked_; }

    // How far the mouse moved since the last frame, in pixels. Call once per
    // frame while the mouse is locked.
    ENGINE_API Vec2 TakeMovement();

private:
    bool locked_ = false;
    int ignoredFrames_ = 0;
    Vec2 oldMouse_;
};

} // namespace engine
