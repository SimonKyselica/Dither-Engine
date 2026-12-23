#include "scene_overlay.h"

#include <algorithm>
#include <cmath>

using namespace engine;

namespace {

constexpr float kNearest = 0.05f;

} // namespace

SceneOverlay::SceneOverlay(const CameraView& view, ImVec2 corner, ImVec2 size)
    : camera_(view.Placement()),
      halfHeight_(std::tan(view.fieldOfView * 0.5f * kDegreesToRadians)), corner_(corner),
      size_(size) {}

// In camera space, X is right, Y is up and Z is the distance in front of it.
Vec3 SceneOverlay::ToCamera(Vec3 point) const {
    const Vec3 offset = point - camera_.origin;
    return {Dot(offset, camera_.axes[0]), Dot(offset, camera_.axes[1]),
            -Dot(offset, camera_.axes[2])};
}

ImVec2 SceneOverlay::CameraToScreen(Vec3 point) const {
    const float height = point.z * halfHeight_;
    const float width = height * size_.x / size_.y;
    return {corner_.x + size_.x * (0.5f + 0.5f * point.x / width),
            corner_.y + size_.y * (0.5f - 0.5f * point.y / height)};
}

std::optional<ImVec2> SceneOverlay::ToScreen(Vec3 point) const {
    const Vec3 inCamera = ToCamera(point);
    if (inCamera.z < kNearest) {
        return std::nullopt;
    }
    return CameraToScreen(inCamera);
}

void SceneOverlay::Line(Vec3 from, Vec3 to, ImU32 color) const {
    Vec3 a = ToCamera(from);
    Vec3 b = ToCamera(to);
    if (a.z < kNearest && b.z < kNearest) {
        return;
    }
    // Cut off the part behind the camera. It would appear in the wrong place.
    const Vec3 cut = a + (b - a) * ((kNearest - a.z) / (b.z - a.z));
    if (a.z < kNearest) {
        a = cut;
    } else if (b.z < kNearest) {
        b = cut;
    }
    ImGui::GetWindowDrawList()->AddLine(CameraToScreen(a), CameraToScreen(b), color, 1.5f);
}

void SceneOverlay::Box(const Matrix4& placement, const Bounds& bounds, ImU32 color) const {
    const auto corner = [&](int index) {
        return placement.Point({index & 1 ? bounds.high.x : bounds.low.x,
                                index & 2 ? bounds.high.y : bounds.low.y,
                                index & 4 ? bounds.high.z : bounds.low.z});
    };
    // An edge connects two corners that differ in one direction only.
    for (int from = 0; from < 8; ++from) {
        for (const int direction : {1, 2, 4}) {
            if ((from & direction) == 0) {
                Line(corner(from), corner(from | direction), color);
            }
        }
    }
}

void SceneOverlay::Circle(Vec3 center, Vec3 arm1, Vec3 arm2, ImU32 color) const {
    Arc(center, arm1, arm2, 1.0f, color);
}

void SceneOverlay::Capsule(Vec3 center, Vec3 right, Vec3 up, Vec3 back, ImU32 color) const {
    const float radius = Length(right);
    const Vec3 end = Normalize(up) * radius;
    const Vec3 straight = Normalize(up) * std::max(Length(up) - radius, 0.0f);
    const Vec3 top = center + straight;
    const Vec3 bottom = center - straight;
    Circle(top, right, back, color);
    Circle(bottom, right, back, color);
    for (const Vec3 side : {right, back}) {
        Arc(top, side, end, 0.5f, color);
        Arc(bottom, side, -end, 0.5f, color);
        Line(top + side, bottom + side, color);
        Line(top - side, bottom - side, color);
    }
}

void SceneOverlay::Arc(Vec3 center, Vec3 arm1, Vec3 arm2, float turns, ImU32 color) const {
    const int parts = static_cast<int>(32.0f * turns);
    Vec3 previous = center + arm1;
    for (int i = 1; i <= parts; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / 32.0f;
        const Vec3 next = center + arm1 * std::cos(angle) + arm2 * std::sin(angle);
        Line(previous, next, color);
        previous = next;
    }
}
