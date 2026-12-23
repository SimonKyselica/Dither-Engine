#pragma once

#include <array>
#include <cmath>

namespace engine {

inline constexpr float kPi = 3.14159265358979f;
inline constexpr float kDegreesToRadians = kPi / 180.0f;

// Goes from one number towards another, but not further than `step`. Call it every
// frame with speed * dt for a smooth change.
constexpr float MoveTowards(float from, float to, float step) {
    if (to > from) {
        return to - from <= step ? to : from + step;
    }
    return from - to <= step ? to : from - step;
}

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
    bool operator==(const Vec2&) const = default;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool operator==(const Vec3&) const = default;
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 v) { return {-v.x, -v.y, -v.z}; }
constexpr Vec3 operator*(Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
constexpr Vec3& operator+=(Vec3& a, Vec3 b) { return a = a + b; }

// How much two directions agree: 1 = same, 0 = at a right angle, -1 = opposite.
constexpr float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// A direction at a right angle to both inputs.
constexpr Vec3 Cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float Length(Vec3 v) { return std::sqrt(Dot(v, v)); }

inline Vec3 Normalize(Vec3 v) {
    const float length = Length(v);
    return length > 0.0f ? v * (1.0f / length) : v;
}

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

} // namespace engine
