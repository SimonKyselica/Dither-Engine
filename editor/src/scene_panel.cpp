#include "scene_panel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "imgui.h"
#include "ImGuizmo.h"

#include "engine/camera_view.h"

#include "drag_and_drop.h"
#include "objects.h"
#include "scene_overlay.h"

using namespace engine;

namespace {

constexpr ImU32 kSelectionColor = IM_COL32(255, 150, 40, 255);
constexpr ImU32 kSolidColor = IM_COL32(110, 230, 120, 255);
constexpr ImU32 kTriggerColor = IM_COL32(80, 200, 255, 255);
constexpr float kIconSize = 9.0f;

// Places the largest picture with the right shape in the middle of the panel.
struct PicturePlace {
    ImVec2 corner;
    ImVec2 size;
    int pixelWidth = 0;
    int pixelHeight = 0;
    bool visible = false;
};

PicturePlace PlacePicture(const RenderSettings& look) {
    // High-resolution screens have several real pixels per layout point.
    const float pixelsPerPoint = std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
    const ImVec2 panel = ImGui::GetContentRegionAvail();
    const auto width = static_cast<float>(look.width);
    const auto height = static_cast<float>(look.height);
    float scale = std::min(panel.x / width, panel.y / height) * pixelsPerPoint;
    if (look.lowResolution && scale > 1.0f) {
        // Whole numbers only, so that all the big pixels are the same size.
        scale = std::floor(scale);
    }
    PicturePlace place;
    place.size = {width * scale / pixelsPerPoint, height * scale / pixelsPerPoint};
    const ImVec2 start = ImGui::GetCursorScreenPos();
    place.corner = {start.x + std::floor((panel.x - place.size.x) * 0.5f),
                    start.y + std::floor((panel.y - place.size.y) * 0.5f)};
    place.pixelWidth = static_cast<int>(place.size.x * pixelsPerPoint);
    place.pixelHeight = static_cast<int>(place.size.y * pixelsPerPoint);
    place.visible = place.pixelWidth > 0 && place.pixelHeight > 0;
    return place;
}

void ShowPicture(const Picture& picture, const PicturePlace& place) {
    ImGui::SetCursorScreenPos(place.corner);
    // Swapping top and bottom flips the picture the right way up.
    ImGui::Image(static_cast<ImTextureID>(picture.Texture()), place.size, {0, 1}, {1, 0});
}

void ToolButton(Editor& editor, const char* label, Tool tool) {
    const bool active = editor.tool == tool;
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    if (ImGui::Button(label)) {
        editor.tool = tool;
    }
    if (active) {
        ImGui::PopStyleColor();
    }
    ImGui::SameLine();
}

void DrawToolbar(Editor& editor) {
    ToolButton(editor, "Move (W)", Tool::Move);
    ToolButton(editor, "Rotate (E)", Tool::Rotate);
    ToolButton(editor, "Scale (R)", Tool::Scale);
    ImGui::Checkbox("Own axes", &editor.localAxes);
    ImGui::SetItemTooltip("The handles follow the object's own direction instead of the world's.");
    ImGui::SameLine();
    ImGui::Checkbox("Snap", &editor.snap);
    ImGui::SetItemTooltip("Moves by 0.5, turns by 15 degrees and scales by 0.1.\n"
                          "Hold Ctrl (Cmd on a Mac) to snap for a moment.");
    ImGui::SameLine();
    if (ImGui::Checkbox("Animate", &editor.animateScene)) {
        RestartAnimations(editor);
    }
    ImGui::SetItemTooltip("Shows how characters move, without playing the game.");
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    ImGui::SetItemTooltip("Click an object to select it.\n"
                          "Hold the right mouse button to look around, and fly with\n"
                          "W A S D, Q down and E up. Shift is faster, the wheel sets the speed.\n"
                          "F looks at the selected object. Delete removes it.");
    ImGui::SameLine();
    const RenderStats& stats = editor.stats;
    ImGui::TextDisabled("%.0f FPS | %d objects | %d triangles",
                        static_cast<double>(ImGui::GetIO().Framerate), stats.drawn,
                        stats.triangles);
    ImGui::SetItemTooltip("What is drawn right now. %d more objects are out of sight.",
                          stats.skipped);
}

// --- Handles ----------------------------------------------------------------

using MatrixNumbers = std::array<float, 16>;

MatrixNumbers ToNumbers(const Matrix4& m) {
    const auto& [x, y, z] = m.axes;
    return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0,
            m.origin.x, m.origin.y, m.origin.z, 1};
}

Matrix4 FromNumbers(const MatrixNumbers& m) {
    return {{Vec3{m[0], m[1], m[2]}, Vec3{m[4], m[5], m[6]}, Vec3{m[8], m[9], m[10]}},
            {m[12], m[13], m[14]}};
}

MatrixNumbers Perspective(const CameraView& view, float aspect) {
    constexpr float kNear = 0.05f;
    constexpr float kFar = 500.0f;
    const float scale = 1.0f / std::tan(view.fieldOfView * 0.5f * kDegreesToRadians);
    return {scale / aspect, 0, 0, 0, 0, scale, 0, 0, 0, 0, (kFar + kNear) / (kNear - kFar), -1,
            0, 0, 2 * kFar * kNear / (kNear - kFar), 0};
}

float Ratio(float changed, float original) {
    return original > 0.0f ? changed / original : 1.0f;
}

// Returns true while the mouse is over the handles or drags them.
bool DrawHandles(Editor& editor, const PicturePlace& place) {
    World& world = editor.world;
    const CameraView& view = editor.camera.View();
    const Matrix4 before = world.WorldMatrix(editor.selected);
    const auto toView = Inverse(view.Placement());
    if (!toView) {
        return false;
    }

    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(place.corner.x, place.corner.y, place.size.x, place.size.y);
    ImGuizmo::SetGizmoSizeClipSpace(0.16f); // easier to hit than the usual 0.1
    ImGuizmo::Enable(!editor.camera.IsFlying());
    const MatrixNumbers viewNumbers = ToNumbers(*toView);
    const MatrixNumbers projection = Perspective(view, place.size.x / place.size.y);
    MatrixNumbers matrix = ToNumbers(before);

    ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
    float step = 0.5f;
    if (editor.tool == Tool::Rotate) {
        operation = ImGuizmo::ROTATE;
        step = 15.0f;
    } else if (editor.tool == Tool::Scale) {
        operation = ImGuizmo::SCALE;
        step = 0.1f;
    }
    const float steps[] = {step, step, step};
    const bool snap = editor.snap || ImGui::GetIO().KeyCtrl;
    if (ImGuizmo::Manipulate(viewNumbers.data(), projection.data(), operation,
                             editor.localAxes ? ImGuizmo::LOCAL : ImGuizmo::WORLD, matrix.data(),
                             nullptr, snap ? steps : nullptr)) {
        const Matrix4 after = FromNumbers(matrix);
        const Entity parent = world.Parent(editor.selected);
        const auto toParent = Inverse(parent == kNoEntity ? Matrix4{} : world.WorldMatrix(parent));
        Transform& transform = world.Get<Transform>(editor.selected);
        // Each tool changes only its own numbers. Taking all of them from the
        // matrix would slowly add small errors to the others.
        if (toParent && editor.tool == Tool::Move) {
            transform.position = toParent->Point(after.origin);
        } else if (toParent && editor.tool == Tool::Rotate) {
            Matrix4 local = *toParent * after;
            // A mirrored object has axes that point backwards. That is part of
            // its scale and not of its rotation.
            const float signs[] = {transform.scale.x, transform.scale.y, transform.scale.z};
            for (int axis = 0; axis < 3; ++axis) {
                local.axes[axis] = local.axes[axis] * (signs[axis] < 0.0f ? -1.0f : 1.0f);
            }
            transform.rotation = RotationOf(local, transform.rotation);
        } else if (editor.tool == Tool::Scale) {
            Vec3& scale = transform.scale;
            scale.x *= Ratio(Length(after.axes[0]), Length(before.axes[0]));
            scale.y *= Ratio(Length(after.axes[1]), Length(before.axes[1]));
            scale.z *= Ratio(Length(after.axes[2]), Length(before.axes[2]));
        }
        editor.edited = true;
    }
    return ImGuizmo::IsOver() || ImGuizmo::IsUsing();
}

// --- Lights, cameras and the selection --------------------------------------

ImU32 Tinted(Vec3 color) {
    const auto byte = [](float value) {
        return static_cast<int>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
    };
    return IM_COL32(byte(color.x), byte(color.y), byte(color.z), 255);
}

struct Icons {
    Entity nearest = kNoEntity; // the icon under the mouse
    float distance = kIconSize * 1.4f;

    void Add(Entity entity, ImVec2 position) {
        const ImVec2 mouse = ImGui::GetMousePos();
        const float away = std::hypot(mouse.x - position.x, mouse.y - position.y);
        if (away < distance) {
            distance = away;
            nearest = entity;
        }
    }
};

// Some objects are invisible, so they get an icon to click on.
Icons DrawIcons(Editor& editor, const SceneOverlay& overlay) {
    Icons icons;
    ImDrawList& list = *ImGui::GetWindowDrawList();
    World& world = editor.world;
    const auto outline = [&](Entity entity) {
        return entity == editor.selected ? kSelectionColor : IM_COL32(0, 0, 0, 200);
    };
    for (auto [entity, light] : world.View<Light>().each()) {
        if (const auto at = overlay.ToScreen(world.WorldMatrix(entity).origin)) {
            for (int ray = 0; ray < 8; ++ray) {
                const float angle = static_cast<float>(ray) * kPi / 4.0f;
                const ImVec2 direction{std::cos(angle), std::sin(angle)};
                list.AddLine({at->x + direction.x * 6, at->y + direction.y * 6},
                             {at->x + direction.x * kIconSize, at->y + direction.y * kIconSize},
                             outline(entity), 2.0f);
            }
            list.AddCircleFilled(*at, 5.0f, Tinted(light.color));
            list.AddCircle(*at, 5.0f, outline(entity), 0, 1.5f);
            icons.Add(entity, *at);
        }
    }
    for (auto [entity, camera] : world.View<engine::Camera>().each()) {
        if (const auto at = overlay.ToScreen(world.WorldMatrix(entity).origin)) {
            const ImVec2 low{at->x - 8, at->y - 5};
            const ImVec2 high{at->x + 4, at->y + 5};
            list.AddRectFilled(low, high, IM_COL32(230, 230, 230, 255), 2.0f);
            list.AddRect(low, high, outline(entity), 2.0f, 0, 1.5f);
            list.AddTriangleFilled({at->x + 4, at->y}, {at->x + 9, at->y - 4},
                                   {at->x + 9, at->y + 4}, IM_COL32(230, 230, 230, 255));
            icons.Add(entity, *at);
        }
    }
    for (auto [entity, sound] : world.View<engine::Sound>().each()) {
        if (const auto at = overlay.ToScreen(world.WorldMatrix(entity).origin)) { // a loudspeaker
            const ImU32 color = IM_COL32(230, 140, 255, 255);
            const ImVec2 cone[] = {{at->x - 7, at->y - 3}, {at->x - 3, at->y - 3},
                                   {at->x + 2, at->y - 8}, {at->x + 2, at->y + 8},
                                   {at->x - 3, at->y + 3}, {at->x - 7, at->y + 3}};
            list.AddConcavePolyFilled(cone, 6, color);
            list.AddPolyline(cone, 6, outline(entity), ImDrawFlags_Closed, 1.5f);
            for (const float radius : {5.0f, 9.0f}) {
                list.PathArcTo({at->x + 2, at->y}, radius, -0.8f, 0.8f);
                list.PathStroke(color, 0, 2.0f);
            }
            icons.Add(entity, *at);
        }
    }
    for (auto [entity, collider] : world.View<Collider>().each()) {
        const auto at = collider.trigger
                            ? overlay.ToScreen(world.WorldMatrix(entity).Point(collider.center))
                            : std::nullopt;
        if (at) {
            const ImVec2 low{at->x - 6, at->y - 6};
            const ImVec2 high{at->x + 6, at->y + 6};
            list.AddRectFilled(low, high, kTriggerColor, 2.0f);
            list.AddRect(low, high, outline(entity), 2.0f, 0, 1.5f);
            icons.Add(entity, *at);
        }
    }
    for (auto [entity, body] : world.View<CharacterController>().each()) {
        const Vec3 middle = world.WorldMatrix(entity).origin + Vec3{0, body.height * 0.5f, 0};
        if (const auto at = overlay.ToScreen(middle)) { // a small person
            const ImVec2 low{at->x - 5, at->y - 1};
            const ImVec2 high{at->x + 5, at->y + 9};
            list.AddRectFilled(low, high, kSolidColor, 4.0f);
            list.AddRect(low, high, outline(entity), 4.0f, 0, 1.5f);
            list.AddCircleFilled({at->x, at->y - 5}, 4.0f, kSolidColor);
            list.AddCircle({at->x, at->y - 5}, 4.0f, outline(entity), 0, 1.5f);
            icons.Add(entity, *at);
        }
    }
    return icons;
}

// The same sizes as in the engine's physics/shapes.cpp.
void DrawCollider(Editor& editor, Entity entity, const SceneOverlay& overlay) {
    World& world = editor.world;
    const Collider& collider = world.Get<Collider>(entity);
    const Matrix4 placement = world.WorldMatrix(entity);
    const ImU32 color = collider.trigger ? kTriggerColor : kSolidColor;
    const auto& [x, y, z] = placement.axes;
    const Vec3 center = placement.Point(collider.center);
    const Vec3 size = collider.size;
    switch (collider.shape) {
    case Collider::Shape::Mesh: {
        const auto* object = world.TryGet<MeshRenderer>(entity);
        if (const auto box = object ? editor.renderer.MeshBounds(object->mesh) : std::nullopt) {
            overlay.Box(placement, *box, color);
        }
        break;
    }
    case Collider::Shape::Box:
        overlay.Box(placement, {collider.center - size * 0.5f, collider.center + size * 0.5f},
                    color);
        break;
    case Collider::Shape::Sphere: {
        const float radius = size.x * 0.5f * std::max({Length(x), Length(y), Length(z)});
        const Vec3 a{radius, 0, 0}, b{0, radius, 0}, c{0, 0, radius};
        overlay.Circle(center, a, b, color);
        overlay.Circle(center, b, c, color);
        overlay.Circle(center, c, a, color);
        break;
    }
    case Collider::Shape::Capsule: {
        const float radius = size.x * 0.5f * std::max(Length(x), Length(z));
        overlay.Capsule(center, Normalize(x) * radius, y * (size.y * 0.5f), Normalize(z) * radius,
                        color);
        break;
    }
    }
}

bool IsInside(World& world, Entity entity, Entity parent) {
    while (world.IsValid(entity) && entity != parent) {
        entity = world.Parent(entity);
    }
    return entity == parent;
}

// Lines around what is solid, for the selected object or for all of them.
void DrawColliders(Editor& editor, const SceneOverlay& overlay) {
    World& world = editor.world;
    const auto isSelected = [&](Entity entity) {
        return world.IsValid(editor.selected) && IsInside(world, entity, editor.selected);
    };
    for (auto [entity, collider] : world.View<Collider>().each()) {
        // A mesh is its own outline. The selection already has a box around it.
        const bool hasOutline = collider.shape != Collider::Shape::Mesh;
        if (editor.showColliders || collider.trigger || (hasOutline && isSelected(entity))) {
            DrawCollider(editor, entity, overlay);
        }
    }
    for (auto [entity, body] : world.View<CharacterController>().each()) {
        if (editor.showColliders || isSelected(entity)) {
            const float half = (body.crouching ? body.crouchHeight : body.height) * 0.5f;
            overlay.Capsule(world.WorldMatrix(entity).origin + Vec3{0, half, 0},
                            {body.radius, 0, 0}, {0, half, 0}, {0, 0, body.radius}, kSolidColor);
        }
    }
}

// Shows how far a light or a sound reaches, and what a camera sees.
void DrawSelection(Editor& editor, Entity selected, const SceneOverlay& overlay) {
    World& world = editor.world;
    const Matrix4 placement = world.WorldMatrix(selected);

    if (const auto box = editor.renderer.BoundsNow(world, selected)) {
        overlay.Box(placement, *box, kSelectionColor);
    } else if (const auto around = VisibleBounds(editor, selected)) {
        overlay.Box({}, *around, IM_COL32(255, 150, 40, 130));
    }

    const auto drawBall = [&](float radius, ImU32 color) {
        const Vec3 x{radius, 0, 0}, y{0, radius, 0}, z{0, 0, radius};
        overlay.Circle(placement.origin, x, y, color);
        overlay.Circle(placement.origin, y, z, color);
        overlay.Circle(placement.origin, z, x, color);
    };
    if (const auto* sound = world.TryGet<engine::Sound>(selected)) {
        drawBall(sound->range, IM_COL32(230, 140, 255, 130));
    }
    if (const auto* light = world.TryGet<Light>(selected)) {
        const Vec3 center = placement.origin;
        if (light->type == Light::Type::Point) {
            drawBall(light->range, IM_COL32(255, 230, 120, 130));
        } else {
            const Vec3 end = center - Normalize(placement.axes[2]) * 2.0f;
            overlay.Line(center, end, IM_COL32(255, 230, 120, 255));
        }
    }
    if (world.TryGet<engine::Camera>(selected)) {
        const CameraView view = ViewFrom(world, selected);
        const float aspect =
            static_cast<float>(editor.project.look.width) / static_cast<float>(editor.project.look.height);
        Vec3 corners[4];
        const Vec2 points[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        for (int i = 0; i < 4; ++i) {
            corners[i] = view.position + view.DirectionThrough(points[i], aspect) * 2.0f;
        }
        for (int i = 0; i < 4; ++i) {
            overlay.Line(view.position, corners[i], kSelectionColor);
            overlay.Line(corners[i], corners[(i + 1) % 4], kSelectionColor);
        }
    }
}

// --- Clicking and dropping --------------------------------------------------

PickedObject UnderMouse(Editor& editor, const PicturePlace& place) {
    const ImVec2 mouse = ImGui::GetMousePos();
    const Vec2 point{(mouse.x - place.corner.x) / place.size.x,
                     (mouse.y - place.corner.y) / place.size.y};
    return editor.renderer.Pick(editor.world, editor.camera.View(), editor.project.look, point,
                                place.size.x / place.size.y);
}

// Where a dropped object goes: on the surface under the mouse, or in the air.
Vec3 PlaceUnderMouse(Editor& editor, const PicturePlace& place) {
    constexpr float kFarthest = 30.0f;
    const CameraView& view = editor.camera.View();
    const PickedObject hit = UnderMouse(editor, place);
    if (hit.entity != kNoEntity && Length(hit.position - view.position) < kFarthest) {
        return hit.position;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const Vec2 point{(mouse.x - place.corner.x) / place.size.x,
                     (mouse.y - place.corner.y) / place.size.y};
    return view.position + view.DirectionThrough(point, place.size.x / place.size.y) * 5.0f;
}

// Takes files from the Project panel. Returns the object that a held material
// would go to.
Entity AcceptFiles(Editor& editor, const PicturePlace& place) {
    Entity target = kNoEntity;
    if (!ImGui::BeginDragDropTarget()) {
        return target;
    }
    bool dropped = false;
    if (const AssetId file =
            AcceptFile({FileKind::Model, FileKind::Prefab, FileKind::Sound}, dropped);
        dropped) {
        AddToScene(editor, file, kNoEntity, PlaceUnderMouse(editor, place));
    }
    if (const AssetId look = AcceptFile({FileKind::Material, FileKind::Picture}, dropped);
        look != AssetId::None) {
        target = UnderMouse(editor, place).entity;
        if (dropped && target != kNoEntity) {
            SetMaterialOf(editor, target, look);
        }
    }
    ImGui::EndDragDropTarget();
    return target;
}

} // namespace

void DrawScenePanel(Editor& editor) {
    editor.sceneHovered = false;
    if (!ImGui::Begin("Scene")) {
        ImGui::End(); // hidden behind the Game panel, so do not draw the scene
        return;
    }
    HandleObjectKeys(editor);
    DrawToolbar(editor);
    const PicturePlace place = PlacePicture(editor.project.look);
    if (!place.visible) {
        ImGui::End();
        return;
    }
    const CameraView& view = editor.camera.View();
    editor.stats = editor.renderer.Render(editor.world, view, editor.project.look, place.pixelWidth,
                                          place.pixelHeight, editor.scenePicture);
    ShowPicture(editor.scenePicture, place);
    editor.sceneHovered = ImGui::IsItemHovered();
    const Entity dropTarget = AcceptFiles(editor, place);

    const ImVec2 end{place.corner.x + place.size.x, place.corner.y + place.size.y};
    ImGui::PushClipRect(place.corner, end, true);
    const SceneOverlay overlay(view, place.corner, place.size);
    DrawColliders(editor, overlay);
    const Icons icons = DrawIcons(editor, overlay);
    bool onHandles = false;
    if (editor.world.IsValid(dropTarget)) {
        DrawSelection(editor, dropTarget, overlay);
    } else if (editor.world.IsValid(editor.selected)) {
        DrawSelection(editor, editor.selected, overlay);
        onHandles = DrawHandles(editor, place);
    }
    ImGui::PopClipRect();

    if (editor.sceneHovered && !onHandles && !editor.camera.IsFlying() &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Entity clicked = icons.nearest != kNoEntity ? icons.nearest
                                                          : UnderMouse(editor, place).entity;
        editor.selected = WhatToSelect(editor, clicked);
        editor.selectedFile = AssetId::None;
        editor.revealSelected = true;
    }
    ImGui::End();
}

void DrawGamePanel(Editor& editor) {
    editor.gamePanel = {};
    if (!ImGui::Begin("Game")) {
        ImGui::End();
        return;
    }
    const Entity camera = FindCamera(editor.world);
    const PicturePlace place = PlacePicture(editor.project.look);
    if (camera == kNoEntity) {
        ImGui::TextWrapped("This scene has no Camera. Add one with Create > Camera.");
    } else if (place.visible) {
        editor.renderer.Render(editor.world, ViewFrom(editor.world, camera), editor.project.look,
                               place.pixelWidth, place.pixelHeight, editor.gamePicture);
        ShowPicture(editor.gamePicture, place);
        editor.gamePanel.hovered = ImGui::IsItemHovered();
        editor.gamePanel.clicked = ImGui::IsItemClicked();
        const char* hint = editor.gameInput.HasMouse()   ? "Esc: use the editor"
                           : editor.gameInput.IsPaused() ? "Click here to go on playing"
                                                         : nullptr;
        if (hint) {
            const ImVec2 size = ImGui::CalcTextSize(hint);
            const ImVec2 low{place.corner.x + 6, place.corner.y + 6};
            ImDrawList& list = *ImGui::GetWindowDrawList();
            list.AddRectFilled(low, {low.x + size.x + 12, low.y + size.y + 6},
                               IM_COL32(0, 0, 0, 150), 4.0f);
            list.AddText({low.x + 6, low.y + 3}, IM_COL32(230, 230, 230, 255), hint);
        }
    }
    editor.gamePanel.focused = ImGui::IsWindowFocused();
    ImGui::End();
}
