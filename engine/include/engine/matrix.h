#pragma once

#include <array>
#include <cmath>
#include <optional>

#include "engine/api.h"
#include "engine/components.h"
#include "engine/math.h"

namespace engine {

// Describes any mix of moving, rotating and scaling. The first three columns
// say where the object's own X, Y and Z axes point, and the last one says where
// its origin is.
struct Matrix4 {
    std::array<Vec3, 3> axes{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
    Vec3 origin;
    bool operator==(const Matrix4&) const = default;

    // A direction turns and stretches with the object but does not move.
    constexpr Vec3 Direction(Vec3 v) const {
        return axes[0] * v.x + axes[1] * v.y + axes[2] * v.z;
    }
    constexpr Vec3 Point(Vec3 v) const { return Direction(v) + origin; }

    // Where the object looks. Cameras, lights and people all look along their -Z.
    Vec3 Forward() const { return -Normalize(axes[2]); }
};

// The combination that applies `child` first and `parent` second.
constexpr Matrix4 operator*(const Matrix4& parent, const Matrix4& child) {
    return {{parent.Direction(child.axes[0]), parent.Direction(child.axes[1]),
             parent.Direction(child.axes[2])},
            parent.Point(child.origin)};
}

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
