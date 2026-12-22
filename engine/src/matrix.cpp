#include "engine/matrix.h"

#include <algorithm>

namespace engine {
namespace {

constexpr float kRadiansToDegrees = 1.0f / kDegreesToRadians;

// The angle that points the same way as `degrees` but is nearest to `target`:
// 350 becomes -10 when the target is 0.
float NearestTurn(float degrees, float target) {
    return target + std::remainder(degrees - target, 360.0f);
}

float Difference(Vec3 a, Vec3 b) {
    return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z);
}

} // namespace

std::optional<Matrix4> Inverse(const Matrix4& matrix) {
    const auto& [a, b, c] = matrix.axes;
    const float volume = Dot(a, Cross(b, c));
    if (std::abs(volume) < 1e-12f) {
        return std::nullopt;
    }
    const Vec3 rowX = Cross(b, c) * (1.0f / volume);
    const Vec3 rowY = Cross(c, a) * (1.0f / volume);
    const Vec3 rowZ = Cross(a, b) * (1.0f / volume);
    const Vec3 origin{Dot(rowX, matrix.origin), Dot(rowY, matrix.origin),
                      Dot(rowZ, matrix.origin)};
    return Matrix4{{Vec3{rowX.x, rowY.x, rowZ.x}, Vec3{rowX.y, rowY.y, rowZ.y},
                    Vec3{rowX.z, rowY.z, rowZ.z}},
                   origin * -1.0f};
}

Vec3 RotationOf(const Matrix4& matrix, Vec3 closeTo) {
    // Stretched parents can push the axes out of their right angles, so first
    // make clean ones.
    const Vec3 z = Normalize(matrix.axes[2]);
    const Vec3 x = Normalize(matrix.axes[0] - z * Dot(matrix.axes[0], z));
    const Vec3 y = Cross(z, x);

    // These undo the formulas in ToMatrix.
    Vec3 first;
    first.x = std::asin(std::clamp(-z.y, -1.0f, 1.0f)) * kRadiansToDegrees;
    if (std::abs(z.y) > 0.99999f) {
        // Straight up or down, Y and Z turn around the same line. Use only Y.
        first.y = std::atan2(-x.z, x.x) * kRadiansToDegrees;
    } else {
        first.y = std::atan2(z.x, z.z) * kRadiansToDegrees;
        first.z = std::atan2(x.y, y.y) * kRadiansToDegrees;
    }

    // Two sets of angles always describe the same rotation. Take the one that
    // looks most like the old numbers, so they do not jump while you turn.
    Vec3 second{180.0f - first.x, first.y + 180.0f, first.z + 180.0f};
    for (Vec3* angles : {&first, &second}) {
        *angles = {NearestTurn(angles->x, closeTo.x), NearestTurn(angles->y, closeTo.y),
                   NearestTurn(angles->z, closeTo.z)};
    }
    return Difference(second, closeTo) + 0.01f < Difference(first, closeTo) ? second : first;
}

Transform ToTransform(const Matrix4& matrix, Vec3 closeTo) {
    Matrix4 unmirrored = matrix;
    Vec3 scale{Length(matrix.axes[0]), Length(matrix.axes[1]), Length(matrix.axes[2])};
    if (Dot(matrix.axes[0], Cross(matrix.axes[1], matrix.axes[2])) < 0.0f) {
        // Mirrored. Which axis is flipped cannot be told apart, so pick X.
        scale.x = -scale.x;
        unmirrored.axes[0] = matrix.axes[0] * -1.0f;
    }
    return {.position = matrix.origin, .rotation = RotationOf(unmirrored, closeTo), .scale = scale};
}

} // namespace engine
