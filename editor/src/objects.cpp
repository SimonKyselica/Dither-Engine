#include "objects.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"

#include "engine/camera_view.h"
#include "engine/files.h"
#include "engine/mesh.h"
#include "engine/path_text.h"
#include "engine/prefab.h"

using namespace engine;

namespace {

struct Recipe {
    NewObject kind;
    const char* name;
    const char* mesh;
};
constexpr Recipe kRecipes[] = {
    {NewObject::Empty, "Empty", ""},
    {NewObject::Cube, "Cube", "basic/cube"},
    {NewObject::Sphere, "Sphere", "basic/sphere"},
    {NewObject::Cylinder, "Cylinder", "basic/cylinder"},
    {NewObject::Floor, "Floor", "basic/plane"},
    {NewObject::PointLight, "Point light", ""},
    {NewObject::DirectionalLight, "Directional light", ""},
    {NewObject::Camera, "Camera", ""},
    {NewObject::Character, "Character", ""},
    {NewObject::Trigger, "Trigger", ""},
    {NewObject::Sound, "Sound", ""},
};

// Adds a number if a neighbour already has this name: "Crate", "Crate 2", ...
std::string FreeName(World& world, Entity parent, std::string name) {
    const auto& siblings = ChildrenOf(world, parent);
    const auto taken = [&](const std::string& candidate) {
        return std::any_of(siblings.begin(), siblings.end(), [&](Entity entity) {
            return world.Get<Name>(entity).value == candidate;
        });
    };
    if (!taken(name)) {
        return name;
    }
    // "Crate 2" continues with "Crate 3", not with "Crate 2 2".
    const std::size_t end = name.find_last_not_of("0123456789");
    if (end != std::string::npos && end + 1 < name.size() && name[end] == ' ') {
        name.resize(end);
    }
    for (int number = 2;; ++number) {
        const std::string candidate = name + " " + std::to_string(number);
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

float Rounded(float value) {
    return std::round(value * 10.0f) / 10.0f;
}

// Where the middle of the Scene view touches something, or a point in the air.
Vec3 PointInFrontOfView(const Editor& editor, World& world, bool restsOnGround) {
    constexpr float kFarthest = 8.0f;
    const CameraView& view = editor.camera.View();
    const PickedObject hit = editor.renderer.Pick(world, view, editor.project.look, {0.5f, 0.5f}, 1.0f);
    Vec3 point = view.position + view.Forward() * 5.0f;
    if (hit.entity != kNoEntity && Length(hit.position - view.position) < kFarthest) {
        point = hit.position;
        if (restsOnGround) {
            point.y += 0.5f; // the shapes are 1 unit high
        }
    }
    return {Rounded(point.x), Rounded(point.y), Rounded(point.z)};
}

void Include(std::optional<Bounds>& bounds, Vec3 point) {
    if (!bounds) {
        bounds = Bounds{point, point};
        return;
    }
    Vec3& low = bounds->low;
    Vec3& high = bounds->high;
    low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
    high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
}

void IncludeEntity(Editor& editor, Entity entity, std::optional<Bounds>& bounds) {
    if (const auto box = editor.renderer.BoundsNow(editor.world, entity)) {
        const Matrix4 matrix = editor.world.WorldMatrix(entity);
        for (int corner = 0; corner < 8; ++corner) {
            Include(bounds, matrix.Point({corner & 1 ? box->high.x : box->low.x,
                                          corner & 2 ? box->high.y : box->low.y,
                                          corner & 4 ? box->high.z : box->low.z}));
        }
    }
    for (const Entity child : editor.world.Children(entity)) {
        IncludeEntity(editor, child, bounds);
    }
}

} // namespace

void CreateObject(Editor& editor, NewObject kind, Entity parent) {
    World& world = editor.world;
    const Recipe& recipe = *std::find_if(std::begin(kRecipes), std::end(kRecipes),
                                         [kind](const Recipe& r) { return r.kind == kind; });
    Transform transform;
    const bool isShape = *recipe.mesh != '\0' && kind != NewObject::Floor;
    if (parent == kNoEntity && kind != NewObject::Floor) {
        transform.position = PointInFrontOfView(editor, world, isShape);
    }

    const std::string name = FreeName(world, parent, recipe.name);
    const Entity entity = world.CreateEntity(name, parent);
    if (*recipe.mesh != '\0') {
        world.Add(entity, MeshRenderer{.mesh = Asset(recipe.mesh)});
        world.Add(entity, Collider{});
        FitCollider(editor, entity);
    }
    if (kind == NewObject::Cube) {
        world.Get<Collider>(entity).shape = Collider::Shape::Box;
    } else if (kind == NewObject::Sphere) {
        world.Get<Collider>(entity).shape = Collider::Shape::Sphere;
    } else if (kind == NewObject::Floor) {
        // Fast things cannot fall through something that is as thick as this.
        world.Get<Collider>(entity) = {
            .shape = Collider::Shape::Box, .center = {0, -0.25f, 0}, .size = {10, 0.5f, 10}};
    }
    if (kind == NewObject::PointLight) {
        world.Add<Light>(entity);
        transform.position.y += 1.0f; // not inside the floor
    } else if (kind == NewObject::DirectionalLight) {
        world.Add(entity, Light{.type = Light::Type::Directional});
        transform.rotation = {-50.0f, 30.0f, 0.0f};
        transform.position.y += 2.0f;
    } else if (kind == NewObject::Camera) {
        world.Add<engine::Camera>(entity);
        if (parent == kNoEntity) {
            // A new camera sees what you see now.
            const CameraView& view = editor.camera.View();
            transform.position = view.position;
            transform.rotation = {view.pitch, view.yaw, 0.0f};
        }
    } else if (kind == NewObject::Character) {
        if (FindCamera(world) != kNoEntity) {
            editor.message = "The game uses the first Camera in the Hierarchy. Delete the old one.";
        }
        world.Add<CharacterController>(entity);
        const Entity eyes = world.CreateEntity("Eyes", entity);
        world.Get<Transform>(eyes).position.y = 1.65f;
        world.Add<engine::Camera>(eyes);
    } else if (kind == NewObject::Trigger) {
        world.Add(entity,
                  Collider{.shape = Collider::Shape::Box, .size = {2, 2, 2}, .trigger = true});
        transform.position.y += 1.0f; // stands on the floor
    } else if (kind == NewObject::Sound) {
        world.Add<engine::Sound>(entity);
        transform.position.y += 1.0f; // easier to click than on the floor
    }
    world.Get<Transform>(entity) = transform;

    editor.selected = entity;
    editor.revealSelected = true;
    editor.edited = true;
}

void AddToScene(Editor& editor, AssetId file, Entity parent, std::optional<Vec3> position) {
    World& world = editor.world;
    if (parent == kNoEntity && !position) {
        position = PointInFrontOfView(editor, world, false);
    }
    if (KindOfFile(AssetName(file)) == FileKind::Sound) {
        CreateObject(editor, NewObject::Sound, parent);
        world.Get<engine::Sound>(editor.selected).file = file;
        if (position) {
            world.Get<Transform>(editor.selected).position = *position + Vec3{0, 1, 0};
        }
        const std::string name = PathText(PathFromText(AssetName(file)).stem());
        world.Get<Name>(editor.selected).value.clear(); // not its own neighbour
        world.Get<Name>(editor.selected).value = FreeName(world, parent, name);
        editor.message = "Added " + world.Get<Name>(editor.selected).value;
        return;
    }
    const Entity entity = AddPrefab(world, file, parent);
    if (entity == kNoEntity) {
        ShowError(editor, AssetName(file) + " cannot be used. The Console says why.");
        return;
    }
    Name& name = world.Get<Name>(entity);
    const std::string wanted = std::exchange(name.value, {}); // not its own neighbour
    name.value = FreeName(world, parent, wanted);
    Transform& transform = world.Get<Transform>(entity);
    transform.position = position.value_or(Vec3{});
    // Things with their origin in the middle, such as crates, must not sink into
    // the floor.
    if (const auto bounds = VisibleBounds(editor, entity); bounds && position) {
        transform.position.y += std::max(0.0f, position->y - bounds->low.y);
    }
    editor.selected = entity;
    editor.revealSelected = true;
    editor.edited = true;
    editor.message = "Added " + world.Get<Name>(entity).value;
}

void SetMaterialOf(Editor& editor, Entity entity, AssetId material) {
    if (auto* object = editor.world.TryGet<MeshRenderer>(entity)) {
        object->material = material;
        editor.selected = entity;
        editor.revealSelected = true;
        editor.edited = true;
    } else {
        editor.message = "This object has no surface. Drop the file on one of its parts.";
    }
}

void FitCollider(Editor& editor, Entity entity) {
    auto* collider = editor.world.TryGet<Collider>(entity);
    const auto* object = editor.world.TryGet<MeshRenderer>(entity);
    const auto bounds = object ? editor.renderer.MeshBounds(object->mesh) : std::nullopt;
    if (!collider || !bounds) {
        return;
    }
    const Collider around = ColliderAround(*bounds);
    collider->center = around.center;
    collider->size = around.size;
    // These are as wide as their X.
    if (collider->shape == Collider::Shape::Sphere) {
        collider->size.x = std::max({around.size.x, around.size.y, around.size.z});
    } else if (collider->shape == Collider::Shape::Capsule) {
        collider->size.x = std::max(around.size.x, around.size.z);
    }
}

Entity WhatToSelect(Editor& editor, Entity clicked) {
    const auto original = FindOriginal(editor.world, clicked);
    if (!original) {
        return clicked;
    }
    for (Entity entity = editor.selected; editor.world.IsValid(entity);
         entity = editor.world.Parent(entity)) {
        if (entity == original->copy) {
            return clicked;
        }
    }
    return original->copy;
}

void RestartAnimations(Editor& editor) {
    for (auto [entity, animator] : editor.world.View<Animator>().each()) {
        animator.time = 0.0f;
        animator.state = {};
    }
}

void DuplicateSelected(Editor& editor) {
    World& world = editor.world;
    if (!world.IsValid(editor.selected)) {
        return;
    }
    const std::string name = FreeName(world, world.Parent(editor.selected),
                                      world.Get<Name>(editor.selected).value);
    editor.selected = world.DuplicateEntity(editor.selected);
    world.Get<Name>(editor.selected).value = name;
    editor.revealSelected = true;
    editor.edited = true;
}

void DeleteSelected(Editor& editor) {
    if (editor.world.IsValid(editor.selected)) {
        editor.world.DestroyEntity(editor.selected);
        editor.selected = kNoEntity;
        editor.edited = true;
    }
}

std::optional<Bounds> VisibleBounds(Editor& editor, Entity entity) {
    std::optional<Bounds> bounds;
    IncludeEntity(editor, entity, bounds);
    return bounds;
}

void LookAtSelected(Editor& editor) {
    if (!editor.world.IsValid(editor.selected)) {
        return;
    }
    Vec3 center = editor.world.WorldMatrix(editor.selected).origin;
    float radius = 0.5f;
    if (const auto bounds = VisibleBounds(editor, editor.selected)) {
        center = (bounds->low + bounds->high) * 0.5f;
        radius = std::max(radius, Length(bounds->high - bounds->low) * 0.5f);
    }
    CameraView view = editor.camera.View();
    const float halfAngle = view.fieldOfView * 0.5f * kDegreesToRadians;
    view.position = center - view.Forward() * (radius / std::sin(halfAngle) * 1.3f);
    editor.camera.SetView(view);
}

void DrawCreateMenu(Editor& editor, Entity parent) {
    for (const Recipe& recipe : kRecipes) {
        if (recipe.kind == NewObject::Cube || recipe.kind == NewObject::PointLight ||
            recipe.kind == NewObject::Camera || recipe.kind == NewObject::Trigger ||
            recipe.kind == NewObject::Sound) {
            ImGui::Separator();
        }
        if (ImGui::MenuItem(recipe.name)) {
            CreateObject(editor, recipe.kind, parent);
        }
    }
    ImGui::Separator();
    if (ImGui::BeginMenu("Model or prefab")) {
        bool any = false;
        for (const FileKind kind : {FileKind::Prefab, FileKind::Model}) {
            // A copy, because loading a file can change the list.
            const std::vector<AssetId> files = editor.library.Files(kind);
            for (const AssetId file : files) {
                any = true;
                if (ImGui::MenuItem(AssetName(file).c_str())) {
                    AddToScene(editor, file, parent);
                }
            }
        }
        if (!any) {
            ImGui::TextDisabled("Drop .glb, .gltf or .obj files on this window to add them.");
        }
        ImGui::EndMenu();
    }
}

void HandleObjectKeys(Editor& editor) {
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || io.WantTextInput ||
        io.KeyMods != 0 || editor.camera.IsFlying()) {
        return;
    }
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
    if (pressed(ImGuiKey_W)) {
        editor.tool = Tool::Move;
    }
    if (pressed(ImGuiKey_E)) {
        editor.tool = Tool::Rotate;
    }
    if (pressed(ImGuiKey_R)) {
        editor.tool = Tool::Scale;
    }
    if (pressed(ImGuiKey_F)) {
        LookAtSelected(editor);
    }
    // The delete key of a Mac is called Backspace elsewhere.
    if (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)) {
        DeleteSelected(editor);
    }
}
