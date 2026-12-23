#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "engine/math.h"

namespace engine {

// A rotation as four numbers. Unlike three angles, it can be mixed with another one
// without strange detours. Animations use it; everywhere else, degrees are easier.
struct Quaternion {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
    bool operator==(const Quaternion&) const = default;
};

// Where a bone is, relative to the bone it hangs on.
struct BonePlace {
    Vec3 position;
    Quaternion rotation;
    Vec3 scale{1.0f, 1.0f, 1.0f};
    bool operator==(const BonePlace&) const = default;
};

inline Quaternion Normalize(Quaternion q) {
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return length > 0.0f ? Quaternion{q.x / length, q.y / length, q.z / length, q.w / length}
                         : Quaternion{};
}

// Turns by `second` after `first`, like the product of two matrices.
constexpr Quaternion operator*(Quaternion second, Quaternion first) {
    const auto& [ax, ay, az, aw] = second;
    const auto& [bx, by, bz, bw] = first;
    return {aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz};
}

// The same rotation as in a Transform.
inline Quaternion FromDegrees(Vec3 rotation) {
    const Vec3 half = rotation * (0.5f * kDegreesToRadians);
    return Quaternion{0, std::sin(half.y), 0, std::cos(half.y)} *
           Quaternion{std::sin(half.x), 0, 0, std::cos(half.x)} *
           Quaternion{0, 0, std::sin(half.z), std::cos(half.z)};
}

constexpr Vec3 Mix(Vec3 a, Vec3 b, float share) { return a + (b - a) * share; }

// The short way round. This is exact enough for rotations that are close together.
inline Quaternion Mix(Quaternion a, Quaternion b, float share) {
    const float agree = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    const float mine = 1.0f - share;
    const float other = agree < 0.0f ? -share : share; // q and -q are the same rotation
    return Normalize(Quaternion{a.x * mine + b.x * other, a.y * mine + b.y * other,
                                a.z * mine + b.z * other, a.w * mine + b.w * other});
}

// 0 gives the first place, and 1 the second one.
inline BonePlace Mix(const BonePlace& a, const BonePlace& b, float share) {
    return {Mix(a.position, b.position, share), Mix(a.rotation, b.rotation, share),
            Mix(a.scale, b.scale, share)};
}

constexpr Matrix4 MatrixOf(const BonePlace& place) {
    const auto [x, y, z, w] = place.rotation;
    return {{Vec3{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)} *
                 place.scale.x,
             Vec3{2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)} *
                 place.scale.y,
             Vec3{2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)} *
                 place.scale.z},
            place.position};
}

// What the engine remembers about a running Animator.
struct AnimatorState {
    std::string playing;          // the animation during the last update
    bool started = false;         // by a script, which may also have chosen a time
    float previousTime = 0.0f;    // one update ago
    float blended = 0.0f;         // seconds since the last change of the animation
    float sincePose = 0.0f;       // seconds since the bones were moved
    std::vector<BonePlace> bones; // where they are now
    std::vector<BonePlace> from;  // where they were when the animation changed
    // How each joint moves the corners that follow it. Empty until the first update.
    std::vector<Matrix4> joints;
};

} // namespace engine
