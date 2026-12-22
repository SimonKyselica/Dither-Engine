#pragma once

#include <array>
#include <cmath>

#include "engine/camera_view.h"

namespace engine {

// The part of space the camera can see. Objects outside it need not be drawn.
class ViewVolume {
public:
    ViewVolume(const CameraView& camera, float aspect, float nearest, float farthest)
        : position_(camera.position), forward_(camera.Forward()), nearest_(nearest),
          farthest_(farthest) {
        const float halfHeight = std::tan(camera.fieldOfView * 0.5f * kDegreesToRadians);
        const float halfWidth = halfHeight * aspect;
        const Vec3 right = camera.Right();
        const Vec3 up = camera.Up();
        // One plane per side of the picture, each pointing inwards.
        sides_ = {
            Normalize(forward_ * halfWidth + right),
            Normalize(forward_ * halfWidth - right),
            Normalize(forward_ * halfHeight + up),
            Normalize(forward_ * halfHeight - up),
        };
    }

    // True if any part of the ball could be visible. It can be wrong near the
    // corners, but only by drawing too much, never too little.
    bool Touches(Vec3 center, float radius) const {
        const Vec3 offset = center - position_;
        const float depth = Dot(forward_, offset);
        if (depth < nearest_ - radius || depth > farthest_ + radius) {
            return false;
        }
        for (const Vec3& side : sides_) {
            if (Dot(side, offset) < -radius) {
                return false;
            }
        }
        return true;
    }

private:
    Vec3 position_;
    Vec3 forward_;
    float nearest_;
    float farthest_;
    std::array<Vec3, 4> sides_;
};

} // namespace engine
