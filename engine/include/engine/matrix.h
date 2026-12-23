#pragma once

#include <cmath>
#include <optional>

#include "engine/api.h"
#include "engine/components.h"
#include "engine/math.h"

namespace engine {

// Scales first, then rotates around Z, X and Y in that order, then moves.
inline Matrix4 ToMatrix(const Transform& transform) {
    const Vec3 r = transform.rotation * kDegreesToRadians;
    const float sx = std::sin(r.x), cx = std::cos(r.x);
    const float sy = std::sin(r.y), cy = std::cos(r.y);
    const float sz = std::sin(r.z), cz = std::cos(r.z);
    return {{Vec3{cy * cz + sy * sx * sz, cx * sz, cy * sx * sz - sy * cz} * transform.scale.x,
             Vec3{sy * sx * cz - cy * sz, cx * cz, sy * sz + cy * sx * cz} * transform.scale.y,
             Vec3{sy * cx, -sx, cy * cx} * transform.scale.z},
            transform.position};
}

// The matrix that undoes this one, or nothing if that is impossible because the
// object is squashed completely flat.
ENGINE_API std::optional<Matrix4> Inverse(const Matrix4& matrix);

// The rotation inside a matrix, in degrees. Several angles can mean the same
// rotation; this returns the ones that are closest to `closeTo`.
ENGINE_API Vec3 RotationOf(const Matrix4& matrix, Vec3 closeTo = {});

// The opposite of ToMatrix.
ENGINE_API Transform ToTransform(const Matrix4& matrix, Vec3 closeTo = {});

} // namespace engine
