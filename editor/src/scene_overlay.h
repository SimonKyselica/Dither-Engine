#pragma once

#include <optional>

#include "imgui.h"

#include "engine/camera_view.h"
#include "engine/renderer.h"

// Draws lines over the picture of the scene, at positions in the 3D world.
class SceneOverlay {
public:
    // The picture's place on the screen.
    SceneOverlay(const engine::CameraView& view, ImVec2 corner, ImVec2 size);

    // Returns nothing for a point behind the camera.
    std::optional<ImVec2> ToScreen(engine::Vec3 point) const;

    void Line(engine::Vec3 from, engine::Vec3 to, ImU32 color) const;
    void Box(const engine::Matrix4& placement, const engine::Bounds& bounds, ImU32 color) const;
    // A circle through the ends of two arms that stand at a right angle.
    void Circle(engine::Vec3 center, engine::Vec3 arm1, engine::Vec3 arm2, ImU32 color) const;
    // An upright shape with round ends. `up` goes from its middle to its top, and the
    // other two from the middle to the sides.
    void Capsule(engine::Vec3 center, engine::Vec3 right, engine::Vec3 up, engine::Vec3 back,
                 ImU32 color) const;

private:
    // A part of a circle. `turns` is 1 for all of it.
    void Arc(engine::Vec3 center, engine::Vec3 arm1, engine::Vec3 arm2, float turns,
             ImU32 color) const;
    engine::Vec3 ToCamera(engine::Vec3 point) const;
    ImVec2 CameraToScreen(engine::Vec3 point) const;

    engine::Matrix4 camera_;
    float halfHeight_;
    ImVec2 corner_;
    ImVec2 size_;
};
