#include "mouse_lock.h"

#include "imgui.h"
#include "raylib.h"

void MouseLock::Lock() {
    if (locked_) {
        return;
    }
    locked_ = true;
    const Vector2 mouse = GetMousePosition();
    oldMouse_ = {mouse.x, mouse.y};
    DisableCursor();
    // Hiding the pointer also moves it, which would make the view jump.
    ignoredFrames_ = 2;
    // Panels must not react while the mouse is steering a camera.
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
}

void MouseLock::Unlock() {
    if (!locked_) {
        return;
    }
    locked_ = false;
    EnableCursor();
    SetMousePosition(static_cast<int>(oldMouse_.x), static_cast<int>(oldMouse_.y));
    ImGui::GetIO().ConfigFlags &=
        ~(ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange);
}

engine::Vec2 MouseLock::TakeMovement() {
    if (ignoredFrames_ > 0) {
        --ignoredFrames_;
        return {};
    }
    const Vector2 moved = GetMouseDelta();
    return {moved.x, moved.y};
}
