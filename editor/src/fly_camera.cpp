#include "fly_camera.h"

#include <algorithm>
#include <cmath>

#include "raylib.h"

using engine::Vec3;

namespace {

constexpr float kDegreesPerPixel = 0.15f;
constexpr float kFastFactor = 3.0f;

} // namespace

void FlyCamera::Update(bool hovered, float dt) {
    if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        mouse_.Lock();
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || !IsWindowFocused()) {
        mouse_.Unlock();
    }
    if (!IsFlying()) {
        return;
    }

    const engine::Vec2 moved = mouse_.TakeMovement();
    view_.yaw = std::remainder(view_.yaw - moved.x * kDegreesPerPixel, 360.0f);
    view_.pitch = std::clamp(view_.pitch - moved.y * kDegreesPerPixel, -89.0f, 89.0f);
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
