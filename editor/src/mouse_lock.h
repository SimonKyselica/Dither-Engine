#pragma once

#include "engine/mouse_lock.h"

// The same as in an exported game, but the panels of the editor also stop reacting
// while the mouse is steering a camera.
class MouseLock {
public:
    void Lock();
    void Unlock();
    bool IsLocked() const { return lock_.IsLocked(); }
    engine::Vec2 TakeMovement() { return lock_.TakeMovement(); }

private:
    engine::MouseLock lock_;
};
