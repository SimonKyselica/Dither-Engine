#pragma once

#include "engine/camera_view.h"

#include "mouse_lock.h"

// Moves the editor's view like Unity: hold the right mouse button over the
// Scene panel, look with the mouse, and move with W A S D, Q and E.
class FlyCamera {
public:
    explicit FlyCamera(engine::CameraView start) : view_(start) {}

    // Call once per frame. `hovered` says whether the mouse is over the scene.
    void Update(bool hovered, float dt);

    const engine::CameraView& View() const { return view_; }
    void SetView(const engine::CameraView& view) { view_ = view; }
    bool IsFlying() const { return mouse_.IsLocked(); }
    float Speed() const { return speed_; }

private:
    engine::CameraView view_;
    float speed_ = 4.0f; // units per second
    MouseLock mouse_;
};
