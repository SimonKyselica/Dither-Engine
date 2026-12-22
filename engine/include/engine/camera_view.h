#pragma once

#include <cmath>

#include "engine/api.h"
#include "engine/math.h"
#include "engine/matrix.h"
#include "engine/world.h"

namespace engine {

// Where the picture is taken from. With all angles at 0 it looks along -Z.
struct CameraView {
    Vec3 position;
    float yaw = 0.0f;   // degrees, positive turns left
    float pitch = 0.0f; // degrees, positive looks up
    float roll = 0.0f;  // degrees, positive tilts the camera to the left
    float fieldOfView = 60.0f; // degrees, from top to bottom

    // The same as a matrix: its axes are right, up and backwards.
    Matrix4 Placement() const {
        return ToMatrix({.position = position, .rotation = {pitch, yaw, roll}});
    }
    Vec3 Right() const { return Placement().axes[0]; }
    Vec3 Up() const { return Placement().axes[1]; }
    Vec3 Forward() const { return Placement().axes[2] * -1.0f; }

    // The direction from the camera through a point of the picture. (0, 0) is
    // the top left corner and (1, 1) the bottom right one. The result is not
    // normalized: it reaches exactly one unit forwards.
    Vec3 DirectionThrough(Vec2 point, float aspect) const {
        const float halfHeight = std::tan(fieldOfView * 0.5f * kDegreesToRadians);
        return Placement().Direction({(point.x * 2.0f - 1.0f) * halfHeight * aspect,
                                      (1.0f - point.y * 2.0f) * halfHeight, -1.0f});
    }
};

// The first entity in the tree with a Camera, or kNoEntity.
ENGINE_API Entity FindCamera(World& world);

// What an entity with a Camera sees.
ENGINE_API CameraView ViewFrom(World& world, Entity camera);

} // namespace engine
