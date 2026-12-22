#include "fly_camera.h"

#include <algorithm>
#include <cmath>

#include "imgui.h"
#include "raylib.h"

using engine::Vec3;

namespace {

constexpr float kDegreesPerPixel = 0.15f;
constexpr float kFastFactor = 3.0f;

} // namespace

void FlyCamera::Start() {
    flying_ = true;
    const Vector2 mouse = GetMousePosition();
    oldMouse_ = {mouse.x, mouse.y};
    DisableCursor();
    // Hiding the cursor also moves it, which would make the view jump.
    ignoredFrames_ = 2;
    // Panels must not react while the mouse is steering the camera.
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
}

void FlyCamera::Stop() {
    flying_ = false;
    EnableCursor();
    SetMousePosition(static_cast<int>(oldMouse_.x), static_cast<int>(oldMouse_.y));
    ImGui::GetIO().ConfigFlags &=
        ~(ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange);
}

void FlyCamera::Update(bool hovered, float dt) {
    if (!flying_ && hovered && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        Start();
    }
    if (flying_ && (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || !IsWindowFocused())) {
        Stop();
    }
    if (!flying_) {
        return;
    }

    if (ignoredFrames_ > 0) {
        --ignoredFrames_;
    } else {
        const Vector2 moved = GetMouseDelta();
        view_.yaw = std::remainder(view_.yaw - moved.x * kDegreesPerPixel, 360.0f);
        view_.pitch = std::clamp(view_.pitch - moved.y * kDegreesPerPixel, -89.0f, 89.0f);
    }
    speed_ = std::clamp(speed_ * std::pow(1.15f, GetMouseWheelMove()), 0.5f, 40.0f);

    // Opposite keys cancel out.
    const auto axis = [](int positive, int negative) {
        return static_cast<float>(IsKeyDown(positive)) - static_cast<float>(IsKeyDown(negative));
    };
    const Vec3 direction = view_.Forward() * axis(KEY_W, KEY_S) +
                           view_.Right() * axis(KEY_D, KEY_A) +
                           Vec3{0.0f, 1.0f, 0.0f} * axis(KEY_E, KEY_Q);
    const float fast = IsKeyDown(KEY_LEFT_SHIFT) ? kFastFactor : 1.0f;
    view_.position += engine::Normalize(direction) * (speed_ * fast * dt);
}
