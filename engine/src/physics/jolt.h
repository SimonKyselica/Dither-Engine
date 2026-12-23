#pragma once

// Includes Jolt, and translates between its types and ours. Jolt.h must always come
// before its other headers.

#include <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/Shape/Shape.h>

#include "engine/math.h"
#include "engine/matrix.h"

namespace engine {

inline JPH::Vec3 ToJolt(Vec3 v) {
    return {v.x, v.y, v.z};
}
inline Vec3 FromJolt(JPH::Vec3Arg v) {
    return {v.GetX(), v.GetY(), v.GetZ()};
}

// A place in the world. Jolt keeps moving and turning apart from stretching: a body
// has a Pose, and all stretching has to be part of its shape.
struct Pose {
    JPH::Vec3 position = JPH::Vec3::sZero();
    JPH::Quat rotation = JPH::Quat::sIdentity();
};

// The moving and turning in a matrix.
Pose PoseOf(const Matrix4& matrix);
Matrix4 ToMatrix(const Pose& pose);

// The matrix as seen from the pose: what remains for the shape.
Matrix4 RelativeTo(const Pose& pose, const Matrix4& matrix);

} // namespace engine
