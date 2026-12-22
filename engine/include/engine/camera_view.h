#pragma once

#include <cmath>

#include "engine/math.h"

namespace engine {

// Where the picture is taken from. With yaw and pitch at 0 it looks along -Z.
struct CameraView {
    Vec3 position;
    float yaw = 0.0f;   // degrees, positive turns left
    float pitch = 0.0f; // degrees, positive looks up
    float fieldOfView = 60.0f; // degrees, from top to bottom

    Vec3 Forward() const {
        const float yawRadians = yaw * kDegreesToRadians;
        const float pitchRadians = pitch * kDegreesToRadians;
        return {-std::sin(yawRadians) * std::cos(pitchRadians), std::sin(pitchRadians),
                -std::cos(yawRadians) * std::cos(pitchRadians)};
    }
    Vec3 Right() const {
        const float yawRadians = yaw * kDegreesToRadians;
        return {std::cos(yawRadians), 0.0f, -std::sin(yawRadians)};
    }
    Vec3 Up() const { return Cross(Right(), Forward()); }
};

} // namespace engine
