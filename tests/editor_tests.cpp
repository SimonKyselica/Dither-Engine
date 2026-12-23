// Uses the real editor with a pretend mouse and keyboard. This needs a graphics
// card, so GitHub's builds leave it out.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "raylib.h"

#include "engine/basic_shapes.h"
#include "engine/camera_view.h"
#include "engine/files.h"
#include "engine/path_text.h"
#include "engine/scene_file.h"

#include "assets.h"
#include "editor_ui.h"
#include "objects.h"
#include "projects.h"
#include "scene_overlay.h"
#include "ui_test_hooks.h"
#include "wav.h"

namespace fs = std::filesystem;
using engine::AssetId;
using engine::Entity;
using engine::kNoEntity;
using engine::Vec3;

namespace {

// A person sitting at the editor.
class User {
public:
    fs::path project = fs::temp_directory_path() /
                       ("dither-editor-" + std::to_string(std::random_device{}()));
    std::set<std::string> held; // keys of the game, such as "W"
    Editor editor;

    User() {
        fs::create_directories(project / "scenes");
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigWindowsMoveFromTitleBarOnly = true;
        io.ConfigMacOSXBehaviors = false; // the same shortcuts on every system
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.DisplaySize = {1400, 840};
        StartRecordingItems();

        editor.openFiles = false;
        editor.readControl = [this](engine::ControlId id) {
            return held.contains(engine::ControlNames()[static_cast<std::size_t>(id)]) ? 1.0f
                                                                                       : 0.0f;
        };
        engine::LoadBasicShapes(editor.renderer);
        OpenProject(editor, project);
        editor.gameLibrary = TEST_GAME;
        REQUIRE(LoadGame(editor));
        Frames(4); // the panels need a moment to find their places
    }

    ~User() {
        ImGui::DestroyContext();
        fs::remove_all(project);
    }

    void Frames(int count) {
        for (int i = 0; i < count; ++i) {
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            TakeRecordedItems();
            ImGui::NewFrame();
            UpdateGame(editor, 1.0f / 60.0f);
            DrawEditor(editor);
            ImGui::Render();
            // Nobody draws the interface here, but ImGui waits for its font.
            for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
                if (texture->Status == ImTextureStatus_WantCreate) {
                    texture->SetTexID(1);
                }
                texture->SetStatus(texture->Status == ImTextureStatus_WantDestroy
                                       ? ImTextureStatus_Destroyed
                                       : ImTextureStatus_OK);
            }
            items_ = TakeRecordedItems();
        }
    }

    // Returns the middle of an item, or nothing if it is not on the screen.
    std::optional<ImVec2> Find(const std::string& label, const std::string& window = "") const {
        for (const UiItem& item : items_) {
            if (item.label == label && (window.empty() || item.window == window)) {
                return ImVec2{(item.low.x + item.high.x) / 2, (item.low.y + item.high.y) / 2};
            }
        }
        return std::nullopt;
    }

    // Whether an item with this label is in any other window, such as a menu.
    bool IsOutside(const std::string& window, const std::string& label) const {
        return std::any_of(items_.begin(), items_.end(), [&](const UiItem& item) {
            return item.label == label && item.window != window;
        });
    }

    ImVec2 Where(const std::string& label, const std::string& window = "") const {
        const auto place = Find(label, window);
        REQUIRE_MESSAGE(place.has_value(), "not on the screen: ", label);
        return *place;
    }

    // ImGui does not report drop-down lists, so find them from a row below.
    ImVec2 RowsAbove(const std::string& label, int rows) const {
        const ImVec2 place = Where(label, "Inspector");
        const float height = ImGui::GetFrameHeightWithSpacing();
        const ImGuiWindow* window = ImGui::FindWindowByName("Inspector");
        return {window->InnerRect.Min.x + 60, place.y - height * static_cast<float>(rows)};
    }

    void MoveTo(ImVec2 place) {
        ImGui::GetIO().AddMousePosEvent(place.x, place.y);
        Frames(2);
    }

    void Hold(bool down, int button = 0) {
        ImGui::GetIO().AddMouseButtonEvent(button, down);
        Frames(2);
    }

    void ClickAt(ImVec2 place, int button = 0) {
        MoveTo(place);
        Hold(true, button);
        Hold(false, button);
        Frames(20); // slow enough not to count as a double click
    }

    void Click(const std::string& label, const std::string& window = "", int button = 0) {
        ClickAt(Where(label, window), button);
    }

    void DoubleClick(const std::string& label, const std::string& window) {
        MoveTo(Where(label, window));
        for (const bool down : {true, false, true, false}) {
            ImGui::GetIO().AddMouseButtonEvent(0, down);
            Frames(1);
        }
        Frames(20);
    }

    void Drag(ImVec2 from, ImVec2 to) {
        MoveTo(from);
        Hold(true);
        for (int step = 1; step <= 10; ++step) {
            const float t = static_cast<float>(step) / 10.0f;
            MoveTo({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
        }
        Hold(false);
        Frames(20);
    }

    void Press(ImGuiKeyChord keys) {
        ImGuiIO& io = ImGui::GetIO();
        const auto key = static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_);
        const auto modifiers = [&](bool down) {
            for (const ImGuiKey modifier : {ImGuiMod_Ctrl, ImGuiMod_Shift}) {
                if (keys & modifier) {
                    io.AddKeyEvent(modifier, down);
                }
            }
        };
        modifiers(true);
        io.AddKeyEvent(key, true);
        Frames(2);
        io.AddKeyEvent(key, false);
        modifiers(false);
        Frames(2);
    }

    void Type(const std::string& text) {
        ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
        Frames(2);
    }

    void Menu(const std::string& menu, const std::string& item) {
        Click(menu, "##MainMenuBar");
        Click(item);
    }

    // Where a point of the world is on the screen.
    ImVec2 InScene(Vec3 point) const {
        // The picture has no label, but it always has the shape of a PS1 screen
        // and lies in the middle of the space below the toolbar.
        const ImGuiWindow* window = ImGui::FindWindowByName("Scene");
        REQUIRE(window);
        const auto place = editorPicture(*window);
        const SceneOverlay overlay(editor.camera.View(), place.Min, place.GetSize());
        const auto screen = overlay.ToScreen(point);
        REQUIRE(screen.has_value());
        return *screen;
    }

    std::string NameOfSelected() {
        return editor.world.IsValid(editor.selected)
                   ? editor.world.Get<engine::Name>(editor.selected).value
                   : "(nothing)";
    }

    engine::Transform& TransformOf(const std::string& name) {
        const Entity entity = editor.world.Find(name);
        REQUIRE_MESSAGE(editor.world.IsValid(entity), "no entity called ", name);
        return editor.world.Get<engine::Transform>(entity);
    }

    std::string Scene() { return engine::SceneToText(editor.world); }

private:
    static ImRect editorPicture(const ImGuiWindow& window) {
        const ImRect space = window.WorkRect;
        const float top = space.Min.y + ImGui::GetFrameHeightWithSpacing();
        const float width = 320.0f;
        const float height = 240.0f;
        const float scale =
            std::floor(std::min(space.GetWidth() / width, (space.Max.y - top) / height));
        const ImVec2 low{space.Min.x + std::floor((space.GetWidth() - width * scale) / 2),
                         top + std::floor((space.Max.y - top - height * scale) / 2)};
        return {low, {low.x + width * scale, low.y + height * scale}};
    }

    std::vector<UiItem> items_;
};

constexpr ImGuiKeyChord kCtrl = ImGuiMod_Ctrl;
constexpr ImGuiKeyChord kCtrlShift = ImGuiMod_Ctrl | ImGuiMod_Shift;

} // namespace

TEST_CASE("a small scene can be built, played and saved without code") {
    User user;
    Editor& editor = user.editor;

    // A floor, a crate on it, and a lamp above.
    user.Menu("Create", "Floor");
    CHECK(user.NameOfSelected() == "Floor");
    user.Menu("Create", "Cube");
    CHECK(user.NameOfSelected() == "Cube");
    user.Menu("Create", "Point light");
    CHECK(user.NameOfSelected() == "Point light");
    CHECK(editor.world.Roots().size() == 5); // with the Camera and the Sun

    user.Click("Cube", "Hierarchy");
    user.Click("Add component", "Inspector");
    user.Click("Spin");
    const std::string before = user.Scene();
    user.Click("Play", "##MainMenuBar");
    REQUIRE(editor.playing);
    user.Frames(30);
    CHECK(user.TransformOf("Cube").rotation.y > 5.0f);
    CHECK(editor.gamePicture.Width() == 320); // the Game panel came to the front
    user.Click("Stop", "##MainMenuBar");
    CHECK_FALSE(editor.playing);
    CHECK(user.Scene() == before);

    // Save it under a new name, and open it again.
    user.Press(kCtrl | ImGuiKey_S);
    REQUIRE(editor.dialog == Dialog::SaveAs);
    user.Type("my žltá room"); // replaces the suggested name
    user.Click("Save");
    CHECK(editor.dialog == Dialog::None);
    const fs::path file = user.project / "scenes" / engine::PathFromText("my žltá room.scene");
    CHECK(fs::exists(file));
    CHECK(editor.sceneFile == file);
    CHECK(editor.history.IsSaved());

    user.Press(kCtrl | ImGuiKey_N);
    CHECK(editor.world.Roots().size() == 2);
    user.Frames(70); // the Project panel looks for new files once per second
    user.DoubleClick("my žltá room.scene", "Project");
    CHECK(user.Scene() == before);
}

TEST_CASE("objects can be clicked and dragged in the scene") {
    User user;
    Editor& editor = user.editor;
    editor.camera.SetView({.position = {0, 0, 6}});
    CreateObject(editor, NewObject::Cube);
    user.TransformOf("Cube").position = {-1.5f, 0, 0};
    CreateObject(editor, NewObject::Sphere);
    user.TransformOf("Sphere").position = {1.5f, 0, 0};
    user.Frames(2);

    user.ClickAt(user.InScene({-1.3f, 0.3f, 0.5f}));
    CHECK(user.NameOfSelected() == "Cube");
    user.ClickAt(user.InScene({1.6f, 0.2f, 0.3f}));
    CHECK(user.NameOfSelected() == "Sphere");
    user.ClickAt(user.InScene({0, -2.5f, 0}));
    CHECK(user.NameOfSelected() == "(nothing)");

    // The red arrow points along X.
    user.ClickAt(user.InScene({-1.3f, 0.3f, 0.5f}));
    const std::string before = user.Scene();
    const auto dragArrow = [&](float distance) {
        const ImVec2 center = user.InScene(user.TransformOf("Cube").position);
        const ImVec2 arrow{center.x + 45, center.y};
        user.Drag(arrow, {arrow.x + distance, arrow.y + 5});
    };
    dragArrow(80);
    const Vec3 moved = user.TransformOf("Cube").position;
    CHECK(moved.x > -1.3f);
    CHECK(moved.y == doctest::Approx(0.0f));
    CHECK(moved.z == doctest::Approx(0.0f));
    CHECK(user.TransformOf("Cube").scale.x == 1.0f);
    CHECK(user.NameOfSelected() == "Cube"); // dragging did not select anything else

    // The whole drag is one step.
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);
    CHECK(user.NameOfSelected() == "Cube");
    user.Press(kCtrlShift | ImGuiKey_Z);
    CHECK(user.TransformOf("Cube").position.x == moved.x);

    // Snapping always lands on halves, starting from -1.5.
    user.Press(kCtrl | ImGuiKey_Z);
    user.Click("Snap", "Scene");
    CHECK(editor.snap);
    dragArrow(90);
    const float snapped = user.TransformOf("Cube").position.x;
    CHECK(snapped > -1.5f);
    CHECK(snapped * 2.0f == doctest::Approx(std::round(snapped * 2.0f)));
}

TEST_CASE("rotating and scaling change only their own numbers") {
    User user;
    Editor& editor = user.editor;
    editor.camera.SetView({.position = {0, 0, 6}});
    // A turned and stretched parent makes this harder.
    CreateObject(editor, NewObject::Empty);
    const Entity parent = editor.selected;
    editor.world.Get<engine::Transform>(parent) = {.rotation = {0, 90, 0}, .scale = {2, 2, 2}};
    CreateObject(editor, NewObject::Cube, parent);
    const Entity cube = editor.selected;
    editor.world.Get<engine::Transform>(cube) = {
        .position = {0.5f, 0, 0}, .rotation = {10, 20, 30}, .scale = {0.5f, -0.5f, 0.5f}};
    user.Frames(2);
    const engine::Transform before = editor.world.Get<engine::Transform>(cube);
    const engine::Matrix4 placement = editor.world.WorldMatrix(cube);

    user.ClickAt(user.InScene({2.2f, -1.9f, 0})); // focuses the Scene panel
    editor.selected = cube;
    user.Press(ImGuiKey_E);
    REQUIRE(editor.tool == Tool::Rotate);
    // The outer ring turns the object around the direction of the camera.
    const ImVec2 center = user.InScene(placement.origin);
    bool turned = false;
    for (float radius = 40; radius < 140 && !turned; radius += 4) {
        user.Drag({center.x + radius, center.y}, {center.x + radius, center.y + 40});
        editor.selected = cube;
        turned = editor.world.Get<engine::Transform>(cube).rotation.x != before.rotation.x;
    }
    REQUIRE(turned);
    const engine::Transform after = editor.world.Get<engine::Transform>(cube);
    CHECK(after.position.x == before.position.x);
    CHECK(after.scale.x == before.scale.x);
    CHECK(after.scale.y == before.scale.y);
    CHECK(std::abs(after.rotation.x - before.rotation.x) < 90.0f); // no sudden jump

    user.Press(ImGuiKey_R);
    REQUIRE(editor.tool == Tool::Scale);
    // The dot in the middle scales all directions at once.
    user.Drag(center, {center.x + 60, center.y});
    const engine::Transform scaled = editor.world.Get<engine::Transform>(cube);
    CHECK(scaled.scale.x > 0.55f);
    CHECK(scaled.scale.y == doctest::Approx(-scaled.scale.x)); // still mirrored
    CHECK(scaled.scale.z == doctest::Approx(scaled.scale.x));
    CHECK(scaled.rotation.x == after.rotation.x);
    CHECK(scaled.position.x == before.position.x);
}

TEST_CASE("lights and cameras can be clicked although they are invisible") {
    User user;
    user.editor.camera.SetView({.position = {0, 2, 20}});
    user.Frames(2);
    user.ClickAt(user.InScene({0, 5, 0}));
    CHECK(user.NameOfSelected() == "Sun");
    user.ClickAt(user.InScene({0, 2, 8}));
    CHECK(user.NameOfSelected() == "Camera");
}

TEST_CASE("new shapes are solid, and fall in Play with a Rigid body") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    using Shape = engine::Collider::Shape;
    user.Menu("Create", "Floor");
    const auto& floor = world.Get<engine::Collider>(editor.selected);
    CHECK(floor.shape == Shape::Box);
    CHECK(floor.center.y + floor.size.y / 2 == 0.0f); // its top is what you see
    user.Menu("Create", "Sphere");
    CHECK(world.Get<engine::Collider>(editor.selected).shape == Shape::Sphere);
    CHECK(world.Get<engine::Collider>(editor.selected).size.x == doctest::Approx(1.0f).epsilon(0.02));
    user.Menu("Create", "Cube");
    CHECK(world.Get<engine::Collider>(editor.selected).shape == Shape::Box);
    CHECK(world.Get<engine::Collider>(editor.selected).size.y == doctest::Approx(1.0f));
    user.TransformOf("Sphere").position = {4, 0.5f, 0};
    user.TransformOf("Cube").position = {0, 3, 0};

    user.Click("Add component", "Inspector");
    user.Click("Rigid body");
    const std::string before = user.Scene();
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    user.Frames(100);
    CHECK(user.TransformOf("Cube").position.y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(user.TransformOf("Sphere").position.y == 0.5f); // solid, but nothing moves it
    user.Press(kCtrl | ImGuiKey_P);
    CHECK(user.Scene() == before);
}

TEST_CASE("a Collider fits around the mesh of its object") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    using Shape = engine::Collider::Shape;
    const Entity plate = world.CreateEntity("Plate");
    world.Add(plate, engine::MeshRenderer{.mesh = engine::Asset("basic/plane")});
    world.CreateEntity("Nothing");
    editor.selected = plate;
    user.Frames(2);
    user.Click("Add component", "Inspector");
    user.Click("Collider");
    auto& collider = world.Get<engine::Collider>(plate);
    CHECK(collider.shape == Shape::Mesh);
    CHECK(collider.size.x == doctest::Approx(10.0f));
    CHECK_FALSE(user.Find("Size", "Inspector").has_value()); // the mesh decides
    CHECK_FALSE(user.Find("Fit to the mesh", "Inspector").has_value());

    collider = {.shape = Shape::Capsule, .center = {1, 2, 3}, .trigger = true};
    editor.edited = true; // as if you had typed this
    user.Frames(2);
    user.Click("Fit to the mesh", "Inspector");
    CHECK(collider.shape == Shape::Capsule);
    CHECK(collider.trigger);
    CHECK(collider.center.y == 0.0f);
    CHECK(collider.size.x == doctest::Approx(10.0f));
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(world.Get<engine::Collider>(world.Find("Plate")).center.x == 1.0f);

    editor.selected = world.Find("Nothing");
    user.Frames(2);
    user.Click("Add component", "Inspector");
    user.Click("Collider");
    CHECK(world.Get<engine::Collider>(editor.selected).shape == Shape::Box);
}

TEST_CASE("triggers and characters can be made and clicked, and colliders be seen") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    editor.camera.SetView({.position = {0, 1, 9}});
    world.DestroyEntity(world.Find("Camera"));
    user.Menu("Create", "Trigger");
    CHECK(world.Get<engine::Collider>(editor.selected).trigger);
    user.TransformOf("Trigger").position = {-2, 1, 0};
    user.Menu("Create", "Character");
    CHECK(user.NameOfSelected() == "Character");
    CHECK(world.TryGet<engine::CharacterController>(editor.selected) != nullptr);
    user.TransformOf("Character").position = {2, 0, 0};
    CHECK(engine::FindCamera(world) == world.Find("Eyes"));
    CHECK(world.WorldMatrix(world.Find("Eyes")).origin.y == doctest::Approx(1.65f));

    editor.selected = kNoEntity;
    user.Frames(2);
    user.ClickAt(user.InScene({-2, 1, 0}));
    CHECK(user.NameOfSelected() == "Trigger");
    user.ClickAt(user.InScene({2, 0.9f, 0}));
    CHECK(user.NameOfSelected() == "Character");

    // Every shape, and also behind the camera.
    CreateObject(editor, NewObject::Cylinder);
    CreateObject(editor, NewObject::Sphere);
    const Entity capsule = world.CreateEntity("Capsule");
    world.Add(capsule, engine::Collider{.shape = engine::Collider::Shape::Capsule,
                                        .size = {1, 2, 1}});
    world.Get<engine::Transform>(capsule).position = {0, 1, 9};
    const auto lines = [&] {
        user.Frames(2);
        return ImGui::FindWindowByName("Scene")->DrawList->VtxBuffer.Size;
    };
    editor.selected = kNoEntity;
    const int few = lines();
    user.Menu("View", "Show all colliders");
    CHECK(editor.showColliders);
    CHECK(lines() > few + 100);
    user.Menu("View", "Show all colliders");
    CHECK(lines() == few);
}

TEST_CASE("the Hierarchy moves, copies and deletes objects") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    CreateObject(editor, NewObject::Cube);
    user.TransformOf("Cube").position = {1, 2, 3};
    CreateObject(editor, NewObject::Sphere);
    user.TransformOf("Sphere").position = {4, 0, 0};
    user.Frames(2);
    const std::string before = user.Scene();

    // Drop the sphere on the middle of the cube's row.
    user.Drag(user.Where("Sphere", "Hierarchy"), user.Where("Cube", "Hierarchy"));
    const Entity cube = world.Find("Cube");
    Entity sphere = world.Find("Sphere");
    REQUIRE(world.Parent(sphere) == cube);
    CHECK(world.WorldMatrix(sphere).origin.x == doctest::Approx(4.0f)); // did not jump
    CHECK(user.TransformOf("Sphere").position.x == doctest::Approx(3.0f));
    CHECK(user.Find("Sphere", "Hierarchy").has_value()); // the cube opened up

    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);
    user.Press(kCtrl | ImGuiKey_Y);
    CHECK(world.Parent(world.Find("Sphere")) == world.Find("Cube"));

    // The top edge of a row means: before this one.
    const ImVec2 camera = user.Where("Camera", "Hierarchy");
    user.Drag(user.Where("Sphere", "Hierarchy"), {camera.x, camera.y - 6});
    CHECK(world.Roots().front() == world.Find("Sphere"));

    // An object cannot go below itself.
    user.Drag(user.Where("Cube", "Hierarchy"), user.Where("Cube", "Hierarchy"));
    CHECK(world.Parent(world.Find("Cube")) == kNoEntity);

    user.Click("Cube", "Hierarchy");
    user.Press(kCtrl | ImGuiKey_D);
    CHECK(user.NameOfSelected() == "Cube 2");
    user.Press(kCtrl | ImGuiKey_D);
    CHECK(user.NameOfSelected() == "Cube 3");
    CHECK(user.TransformOf("Cube 3").position.y == 2.0f);

    user.Click("Cube 3", "Hierarchy");
    user.Press(ImGuiKey_Delete);
    CHECK(world.Find("Cube 3") == kNoEntity);
    CHECK(user.NameOfSelected() == "(nothing)");
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.NameOfSelected() == "Cube 3"); // undo also selects it again

    user.Click("Cube 2", "Hierarchy", 1);
    user.Click("Delete");
    CHECK(world.Find("Cube 2") == kNoEntity);
    user.Click("Cube 3", "Hierarchy", 1);
    user.Click("Add child");
    user.Click("Cylinder");
    CHECK(world.Parent(world.Find("Cylinder")) == world.Find("Cube 3"));
    CHECK(user.TransformOf("Cylinder").position.x == 0.0f);
}

TEST_CASE("the Inspector makes one undo step per change") {
    User user;
    Editor& editor = user.editor;
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    const std::string before = user.Scene();

    // Typing a name is one step, no matter how many letters it has.
    user.Click("##name", "Inspector");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type("B");
    user.Type("ox");
    CHECK(user.NameOfSelected() == "Box");
    user.Press(ImGuiKey_Backspace); // deletes a letter and not the object
    CHECK(user.NameOfSelected() == "Bo");
    user.Press(ImGuiKey_Enter);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);

    const ImVec2 range = user.Where("Fog end", "Environment");
    const float oldEnd = editor.world.environment.fogEnd;
    user.Drag(range, {range.x + 60, range.y});
    CHECK(editor.world.environment.fogEnd > oldEnd);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.world.environment.fogEnd == oldEnd);
    CHECK(user.Scene() == before);

    user.Click("Cube", "Hierarchy");
    user.Click("Add component", "Inspector");
    user.Click("Light");
    CHECK(editor.world.TryGet<engine::Light>(editor.selected) != nullptr);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.world.TryGet<engine::Light>(editor.selected) == nullptr);
}

TEST_CASE("changes during Play are never kept or undone separately") {
    User user;
    Editor& editor = user.editor;
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    const std::string before = user.Scene();

    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    user.Click("Cube", "Hierarchy");
    user.Press(ImGuiKey_Delete);
    CHECK(editor.world.Find("Cube") == kNoEntity);
    const std::string during = user.Scene();
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == during);
    user.Press(kCtrl | ImGuiKey_S);
    CHECK(editor.dialog == Dialog::None);
    CHECK(fs::is_empty(user.project / "scenes"));

    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(editor.playing);
    CHECK(user.Scene() == before);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.world.Find("Cube") == kNoEntity); // the step before Play is still there
}

TEST_CASE("unsaved changes are not lost without asking") {
    User user;
    Editor& editor = user.editor;
    const fs::path file = user.project / "scenes" / "room.scene";
    REQUIRE(SaveSceneAs(editor, file));
    user.Press(kCtrl | ImGuiKey_N); // nothing changed, so no question
    CHECK(editor.dialog == Dialog::None);
    REQUIRE(OpenScene(editor, file));

    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    CHECK_FALSE(editor.history.IsSaved());

    user.Press(kCtrl | ImGuiKey_N);
    REQUIRE(editor.dialog == Dialog::UnsavedChanges);
    user.Click("Cancel");
    CHECK(editor.dialog == Dialog::None);
    CHECK(editor.sceneFile == file);
    CHECK(editor.world.Find("Cube") != kNoEntity);

    // Undoing back to the saved state counts as saved again.
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.history.IsSaved());
    user.Press(kCtrl | ImGuiKey_Y);
    CHECK_FALSE(editor.history.IsSaved());

    user.Press(kCtrl | ImGuiKey_N);
    user.Click("Save");
    CHECK(editor.sceneFile.empty());
    CHECK(editor.world.Find("Cube") == kNoEntity);
    REQUIRE(OpenScene(editor, file));
    CHECK(editor.world.Find("Cube") != kNoEntity); // it was saved first

    DeleteSelected(editor);
    CreateObject(editor, NewObject::Sphere);
    user.Frames(2);
    user.Menu("File", "Quit");
    CHECK_FALSE(editor.quit);
    user.Click("Don't save");
    CHECK(editor.quit);
    REQUIRE(OpenScene(editor, file));
    CHECK(editor.world.Find("Sphere") == kNoEntity);
}

TEST_CASE("saving under the name of another scene asks first") {
    User user;
    Editor& editor = user.editor;
    REQUIRE(SaveSceneAs(editor, user.project / "scenes" / "first.scene"));
    NewScene(editor);
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);

    user.Press(kCtrlShift | ImGuiKey_S);
    user.Type("first");
    CHECK_FALSE(user.Find("Save").has_value());
    user.Press(ImGuiKey_Enter); // too easy to press by accident
    engine::World other;
    REQUIRE(engine::LoadScene(user.project / "scenes" / "first.scene", other).Ok());
    CHECK(other.Find("Cube") == kNoEntity);
    user.Click("Cancel");

    user.Press(kCtrlShift | ImGuiKey_S);
    user.Type("a/b");
    user.Click("Save");
    CHECK(editor.dialog == Dialog::SaveAs); // not a good name, so still asking
    user.Press(ImGuiKey_Escape);
    user.Press(ImGuiKey_Escape);
    CHECK(editor.dialog == Dialog::None);
    CHECK(std::distance(fs::directory_iterator(user.project / "scenes"), {}) == 1);
}

TEST_CASE("a scene that cannot be opened leaves the current one alone") {
    User user;
    Editor& editor = user.editor;
    const fs::path good = user.project / "scenes" / "good.scene";
    const fs::path bad = user.project / "scenes" / "bad.scene";
    REQUIRE(SaveSceneAs(editor, good));
    std::ofstream(bad) << "broken";
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    const std::string before = user.Scene();

    CHECK_FALSE(OpenScene(editor, bad));
    CHECK(user.Scene() == before);
    CHECK(editor.sceneFile == good);
    CHECK(editor.console.Lines().back().level == engine::LogLevel::Error);

    user.Menu("File", "Go back to the saved scene");
    CHECK(editor.world.Find("Cube") == kNoEntity);
    CHECK(editor.history.IsSaved());
    user.Press(kCtrl | ImGuiKey_Z); // a mistake can be undone
    CHECK(user.Scene() == before);
}

TEST_CASE("the Console shows messages from game code") {
    User user;
    engine::Log("Hello");
    engine::Log("Hello");
    engine::LogWarning("Careful");
    REQUIRE(user.editor.console.Lines().size() >= 2);
    const auto& lines = user.editor.console.Lines();
    CHECK(lines[lines.size() - 2].text == "Hello");
    CHECK(lines[lines.size() - 2].count == 2);
    CHECK(lines.back().level == engine::LogLevel::Warning);
    user.editor.panelToFront = "Console";
    user.Frames(3);
    user.Click("Clear", "Console");
    CHECK(lines.empty());
}

// --- Files ------------------------------------------------------------------

namespace {

const fs::path kAssets = TEST_ASSETS;

// Files must get a new time, even when tests are faster than the clock of the
// file system.
void Touch(const fs::path& file) {
    static int saves = 0;
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::seconds(++saves));
}

void CopyInto(const User& user, const char* from, const char* to) {
    fs::create_directories((user.project / to).parent_path());
    fs::copy_file(kAssets / from, user.project / to, fs::copy_options::overwrite_existing);
    Touch(user.project / to);
}

std::string TextOf(const fs::path& file) {
    return engine::ReadWholeFile(file).value_or("(no file)");
}

constexpr int kUntilNoticed = 100; // files are looked at every half second, twice

} // namespace

TEST_CASE("a model can be dragged into the scene and follows its file") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    editor.camera.SetView({.position = {0, 3, 10}, .pitch = -15});
    CreateObject(editor, NewObject::Floor);
    CopyInto(user, "room.glb", "models/room.glb");
    user.Frames(kUntilNoticed);
    const std::string before = user.Scene();

    user.Drag(user.Where("room.glb", "Project"), user.InScene({1, 0, 2}));
    const Entity room = world.Find("room");
    REQUIRE(room != kNoEntity);
    CHECK(user.NameOfSelected() == "room");
    CHECK(user.TransformOf("room").position.x == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(user.TransformOf("room").position.z == doctest::Approx(2.0f).epsilon(0.05));
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);
    user.Press(kCtrl | ImGuiKey_Y);
    user.TransformOf("room") = {.position = {0, 0, 0}};

    // The first click selects the model, and the second one its part.
    editor.selected = kNoEntity;
    user.Frames(2);
    const ImVec2 wall = user.InScene({-1, 2, 1});
    user.ClickAt(wall);
    CHECK(user.NameOfSelected() == "room");
    user.ClickAt({wall.x + 3, wall.y + 3});
    CHECK(user.NameOfSelected() == "Wall");

    // Move the wall, and then save the model again without the other objects.
    user.TransformOf("Handle").position.y = 3.0f;
    user.TransformOf("Wall").position.y = 5.0f;
    editor.edited = true;
    user.Frames(2);
    REQUIRE(SaveSceneAs(editor, user.project / "scenes" / "room.scene"));
    CopyInto(user, "default settings.glb", "models/room.glb");
    user.Frames(kUntilNoticed);
    CHECK(editor.message == "Updated models/room.glb");
    CHECK(user.TransformOf("Wall").position.y == 5.0f);
    CHECK(user.NameOfSelected() == "Wall");
    CHECK(editor.history.IsSaved()); // the scene itself did not change

    // Undo still works across the update, and does not get stuck.
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.TransformOf("Wall").position.y != 5.0f);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(world.Find("room") == kNoEntity);
    user.Press(kCtrl | ImGuiKey_Y);
    user.Press(kCtrl | ImGuiKey_Y);
    CHECK(user.TransformOf("Wall").position.y == 5.0f);

    CopyInto(user, "one.glb", "models/room.glb");
    user.Frames(kUntilNoticed);
    CHECK(world.Find("Wall") == kNoEntity);
    CHECK(world.Find("room") != kNoEntity);
}

TEST_CASE("a file that changes while playing appears at once and stays after Stop") {
    User user;
    Editor& editor = user.editor;
    CopyInto(user, "room.glb", "models/room.glb");
    AddToScene(editor, engine::Asset("models/room.glb"));
    user.Frames(2);
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    const Entity wall = editor.world.Find("Wall");
    CopyInto(user, "one.glb", "models/room.glb");
    user.Frames(kUntilNoticed);
    CHECK(editor.world.IsValid(wall)); // the game may still be using it
    CHECK(editor.renderer.HasMesh(engine::Asset("models/room.glb#Handle mesh")));
    user.Press(kCtrl | ImGuiKey_P);
    CHECK(editor.world.Find("Wall") == kNoEntity);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.world.Find("room") == kNoEntity);
}

TEST_CASE("a character can be animated without playing the game") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    CopyInto(user, "crane.glb", "models/crane.glb");
    user.Frames(kUntilNoticed);
    user.Click("crane.glb", "Project");
    const auto& animations = editor.library.InfoAbout(editor.selectedFile)->animations;
    CHECK(animations.size() == 2);

    AddToScene(editor, engine::Asset("models/crane.glb"));
    user.Frames(4);
    // Undo makes all objects anew, so always look for it again.
    const auto animator = [&]() -> engine::Animator& {
        return world.Get<engine::Animator>(world.Find("crane"));
    };
    CHECK(animator().animation == "Idle");
    CHECK_FALSE(animator().state.joints.empty());
    CHECK(animator().time == 0.0f); // still until somebody wants to see it

    user.ClickAt(user.RowsAbove("Loop", 1));
    CHECK(user.IsOutside("Inspector", "Idle"));
    user.Click("Bend");
    CHECK(animator().animation == "Bend");
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(animator().animation == "Idle");
    user.Press(kCtrl | ImGuiKey_Y);

    const std::string scene = user.Scene();
    user.Click("Animate", "Scene");
    CHECK(editor.animateScene);
    CHECK(animator().time > 0.0f);
    user.Click("Animate", "Scene");
    CHECK(animator().time == 0.0f);
    CHECK(user.Scene() == scene); // that is no change of the scene

    // The box of the selected object fits the pose.
    const auto height = [&] { return VisibleBounds(editor, world.Find("Hook"))->high.y; };
    const float before = height();
    animator().time = 0.99f;
    animator().state = {.playing = "Bend"};
    user.Frames(2);
    CHECK(height() < before - 1.0f);

    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    CHECK(animator().time < 0.5f); // from the beginning
    user.Frames(30);
    CHECK(animator().time > 0.4f);
    user.Press(kCtrl | ImGuiKey_P);
    user.Frames(2);
    CHECK(animator().time == 0.0f);

    // An animation that the file does not have any more.
    CopyInto(user, "gate.glb", "models/crane.glb");
    user.Frames(kUntilNoticed);
    CHECK(animator().animation == "Bend");
}

TEST_CASE("sounds are listened to, and dragged into the scene") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    editor.camera.SetView({.position = {0, 3, 10}, .pitch = -15});
    CreateObject(editor, NewObject::Floor);
    const fs::path elsewhere = user.project.string() + "-elsewhere";
    fs::create_directories(elsewhere);
    std::ofstream(elsewhere / "hum.wav", std::ios::binary) << Wav({0.5f}, 3.0f);
    ImportFiles(editor, {elsewhere / "hum.wav"});
    fs::remove_all(elsewhere);
    const engine::AssetId hum = engine::Asset("sounds/hum.wav");
    CHECK(editor.selectedFile == hum);
    user.Frames(kUntilNoticed);

    user.Click("Listen", "Inspector");
    CHECK(editor.speakers.IsPlaying(editor.listeningTo));
    user.Click("Stop listening", "Inspector");
    CHECK_FALSE(editor.speakers.IsPlaying(editor.listeningTo));
    user.DoubleClick("hum.wav", "Project");
    CHECK(editor.speakers.IsPlaying(editor.listeningTo));

    const std::string before = user.Scene();
    user.Drag(user.Where("hum.wav", "Project"), user.InScene({1, 0, 2}));
    CHECK(user.NameOfSelected() == "hum");
    CHECK(world.Get<engine::Sound>(editor.selected).file == hum);
    CHECK(user.TransformOf("hum").position.x == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(user.TransformOf("hum").position.y == doctest::Approx(1.0f).epsilon(0.05));
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);
    user.Press(kCtrl | ImGuiKey_Y);

    editor.selected = kNoEntity;
    user.Frames(2);
    user.ClickAt(user.InScene(user.TransformOf("hum").position));
    CHECK(user.NameOfSelected() == "hum");

    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    CHECK_FALSE(editor.speakers.IsPlaying(editor.listeningTo));
    REQUIRE(editor.audio);
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(editor.audio);

    // A new version of the file is used at once.
    std::ofstream(user.project / "sounds" / "hum.wav", std::ios::binary) << Wav({0.5f}, 1.0f);
    user.Frames(kUntilNoticed);
    CHECK(editor.speakers.LengthOf(hum) == doctest::Approx(1.0f));
}

TEST_CASE("a material can be made, edited and undone") {
    User user;
    Editor& editor = user.editor;
    editor.camera.SetView({.position = {0, 0, 6}});
    CopyInto(user, "checker.png", "textures/checker.png");
    CreateObject(editor, NewObject::Cube);
    user.TransformOf("Cube").position = {};
    CreateObject(editor, NewObject::Sphere);
    user.TransformOf("Sphere").position = {3, 0, 0};
    user.Frames(kUntilNoticed);
    const auto materialOf = [&](const char* name) {
        return engine::AssetName(
            editor.world.Get<engine::MeshRenderer>(editor.world.Find(name)).material);
    };

    // A picture dropped on an object is a material, too.
    user.Drag(user.Where("checker.png", "Project"), user.InScene({0.1f, 0.1f, 0.5f}));
    CHECK(materialOf("Cube") == "textures/checker.png");
    CHECK(user.NameOfSelected() == "Cube");

    user.Click("New material", "Inspector");
    CHECK(materialOf("Cube") == "materials/Cube.material");
    const fs::path file = user.project / "materials" / "Cube.material";
    const std::string fresh = TextOf(file);
    CHECK(fresh.find("textures/checker.png") != std::string::npos);

    user.Click("Edit material", "Inspector");
    CHECK(editor.selectedFile == engine::Asset("materials/Cube.material"));
    user.Click("Two sided", "Inspector");
    const std::string twoSided = TextOf(file);
    CHECK(twoSided != fresh);
    CHECK(editor.renderer.FindMaterial(editor.selectedFile)->twoSided);
    user.ClickAt(user.RowsAbove("Opacity", 1)); // Blend
    user.Click("Glass");
    const ImVec2 opacity = user.Where("Opacity", "Inspector");
    user.Drag(opacity, {opacity.x + 40, opacity.y}); // one drag is one step
    const std::string glass = TextOf(file);
    CHECK(editor.renderer.FindMaterial(editor.selectedFile)->opacity > 0.5f);

    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.renderer.FindMaterial(editor.selectedFile)->opacity == 0.5f);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(TextOf(file) == twoSided);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(TextOf(file) == fresh);
    CHECK_FALSE(editor.renderer.FindMaterial(editor.selectedFile)->twoSided);
    for (int i = 0; i < 3; ++i) {
        user.Press(kCtrl | ImGuiKey_Y);
    }
    CHECK(TextOf(file) == glass);

    // Undo does not overwrite what another program has written meanwhile.
    std::ofstream(file, std::ios::binary) << R"({"tint": [1, 0, 0]})";
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(TextOf(file) == R"({"tint": [1, 0, 0]})");
    user.Frames(kUntilNoticed);
    CHECK(editor.renderer.FindMaterial(engine::Asset("materials/Cube.material"))->tint ==
          Vec3{1, 0, 0});

    // Dropping it on a field keeps the object in the Inspector.
    user.Click("Sphere", "Hierarchy");
    user.Drag(user.Where("Cube.material", "Project"), user.RowsAbove("Lit", 2)); // Material
    CHECK(user.NameOfSelected() == "Sphere");
    CHECK(materialOf("Sphere") == "materials/Cube.material");
}

TEST_CASE("an object becomes a prefab, and all copies follow it") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    CreateObject(editor, NewObject::Cube);
    world.Get<engine::Name>(editor.selected).value = "Post: \"lamp\"";
    user.TransformOf("Post: \"lamp\"").position = {3, 0, 0};
    CreateObject(editor, NewObject::PointLight, editor.selected);
    user.Frames(2);

    // Drag it from the Hierarchy into the empty part of the Project panel.
    const ImGuiWindow* panel = ImGui::FindWindowByName("Project");
    user.Drag(user.Where("Post: \"lamp\"", "Hierarchy"),
              {panel->InnerRect.Max.x - 60, panel->InnerRect.Max.y - 20});
    const fs::path file = user.project / "prefabs" / "Post_ _lamp_.prefab";
    REQUIRE(fs::exists(file));
    const Entity first = editor.selected;
    CHECK(user.TransformOf("Post: \"lamp\"").position == Vec3{3, 0, 0});
    CHECK(engine::AssetName(world.Get<engine::PrefabLink>(first).source) ==
          "prefabs/Post_ _lamp_.prefab");
    user.Frames(70);
    user.DoubleClick("Post_ _lamp_.prefab", "Project");
    CHECK(user.NameOfSelected() == "Post: \"lamp\" 2");
    const auto light = [&](std::size_t copy) -> engine::Light& {
        return world.Get<engine::Light>(world.Children(world.Roots()[2 + copy])[0]);
    };
    REQUIRE(world.Roots().size() == 4);

    // Each copy has a change of its own. Applying the first one must not touch
    // what is different in the second.
    light(0).intensity = 3.0f;
    light(1).range = 2.0f;
    editor.edited = true;
    user.Frames(2);
    const std::string before = user.Scene();
    const std::string fileBefore = TextOf(file);
    user.Click("Post: \"lamp\"", "Hierarchy");
    user.Click("Apply", "Inspector");
    CHECK(light(0).intensity == 3.0f);
    CHECK(light(1).intensity == 3.0f);
    CHECK(light(1).range == 2.0f);
    CHECK(light(0).range == 8.0f);
    CHECK(TextOf(file) != fileBefore);
    const std::string after = user.Scene();

    user.Press(kCtrl | ImGuiKey_Z); // the scene and the file together
    CHECK(TextOf(file) == fileBefore);
    CHECK(user.Scene() == before);
    CHECK(light(0).intensity == 3.0f);
    CHECK(light(1).intensity == 1.0f);
    user.Press(kCtrl | ImGuiKey_Y);
    CHECK(user.Scene() == after);
    CHECK(light(1).intensity == 3.0f);

    // One value goes back to that of the file.
    editor.selected = world.Children(world.Roots()[3])[0];
    user.Frames(2);
    user.Click("Range", "Inspector", 1);
    user.Click("Use the value of the file");
    CHECK(light(1).range == 8.0f);

    // A prefab cannot contain itself.
    AddToScene(editor, engine::Asset("prefabs/Post_ _lamp_.prefab"), world.Roots()[2]);
    user.Frames(2);
    const std::string fileNow = TextOf(file);
    editor.selected = world.Roots()[2];
    user.Frames(2);
    user.Click("Apply", "Inspector");
    CHECK(TextOf(file) == fileNow);
    CHECK(editor.message.find("cannot contain itself") != std::string::npos);
    user.Click("Reset", "Inspector");
    CHECK(world.Children(world.Roots()[2]).size() == 1);

    user.Click("Unpack", "Inspector");
    CHECK(world.Get<engine::PrefabLink>(world.Roots()[2]).source == AssetId::None);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(world.Get<engine::PrefabLink>(world.Roots()[2]).source != AssetId::None);
}

TEST_CASE("import settings change the model in the scene") {
    User user;
    Editor& editor = user.editor;
    CopyInto(user, "room.glb", "models/room.glb");
    user.Frames(kUntilNoticed);
    const engine::AssetId model = engine::Asset("models/room.glb");
    AddToScene(editor, model);
    editor.selected = kNoEntity;
    user.Click("room.glb", "Project");
    CHECK(editor.selectedFile == model);
    const auto& info = *editor.library.InfoAbout(model);
    CHECK(info.settings.scale == 1.0f);
    const ImVec2 scale = user.Where("Scale", "Inspector");
    user.Drag(scale, {scale.x + 60, scale.y});
    const float changed = editor.library.InfoAbout(model)->settings.scale;
    CHECK(changed > 1.0f);
    CHECK(fs::exists(user.project / "models" / "room.glb.import"));
    CHECK_FALSE(user.Find("room.glb.import", "Project").has_value());
    CHECK(user.TransformOf("Wall").position.y == doctest::Approx(2.0f * changed));
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK_FALSE(fs::exists(user.project / "models" / "room.glb.import"));
    CHECK(user.TransformOf("Wall").position.y == doctest::Approx(2.0f));
    user.Press(kCtrl | ImGuiKey_Y);
    CHECK(user.TransformOf("Wall").position.y == doctest::Approx(2.0f * changed));

    // Walls are solid unless you say otherwise.
    const auto wallIsSolid = [&] {
        return editor.world.TryGet<engine::Collider>(editor.world.Find("Wall")) != nullptr;
    };
    CHECK(wallIsSolid());
    user.Click("Solid", "Inspector");
    CHECK_FALSE(wallIsSolid());
    user.Click("Solid", "Inspector");
    CHECK(wallIsSolid());
}

TEST_CASE("files from anywhere can be dropped on the window") {
    User user;
    Editor& editor = user.editor;
    ImportFiles(editor, {kAssets / "room.obj", kAssets / "checker.png"});
    CHECK(editor.dialog == Dialog::None);
    for (const char* name : {"models/room.obj", "models/room.mtl", "models/checker.png",
                             "models/fence.png", "textures/checker.png"}) {
        CHECK_MESSAGE(fs::exists(user.project / name), name);
    }
    CHECK(editor.selectedFile == engine::Asset("models/room.obj"));
    user.Frames(kUntilNoticed);
    CHECK(user.Find("room.obj", "Project").has_value());

    ImportFiles(editor, {kAssets / "room.obj"}); // nothing is different
    CHECK(editor.dialog == Dialog::None);

    std::ofstream(user.project / "models" / "room.mtl") << "mine";
    ImportFiles(editor, {kAssets / "room.obj"});
    user.Frames(2);
    REQUIRE(editor.dialog == Dialog::ReplaceFiles);
    user.Click("Cancel");
    CHECK(TextOf(user.project / "models" / "room.mtl") == "mine");
    ImportFiles(editor, {kAssets / "room.obj"});
    user.Frames(2);
    user.Click("Replace");
    CHECK(TextOf(user.project / "models" / "room.mtl") == TextOf(kAssets / "room.mtl"));

    ImportFiles(editor, {"somewhere/room.blend"});
    CHECK(editor.message.find("Export") != std::string::npos);
    ImportFiles(editor, {"somewhere/notes.txt"});
    CHECK(editor.message.find("cannot be used") != std::string::npos);
    CHECK(editor.dialog == Dialog::None);
}

TEST_CASE("parts of a model keep their order, but can leave it") {
    User user;
    Editor& editor = user.editor;
    engine::World& world = editor.world;
    CopyInto(user, "room.glb", "models/room.glb");
    AddToScene(editor, engine::Asset("models/room.glb"));
    editor.selected = world.Find("Door");
    editor.revealSelected = true;
    user.Frames(3);
    const std::string before = user.Scene();
    const ImVec2 wall = user.Where("Wall", "Hierarchy");
    user.Drag(user.Where("Door", "Hierarchy"), {wall.x, wall.y - 6});
    CHECK(user.Scene() == before);
    CHECK(editor.message.find("order") != std::string::npos);

    const Vec3 place = world.WorldMatrix(world.Find("Door")).origin;
    const ImVec2 camera = user.Where("Camera", "Hierarchy");
    user.Drag(user.Where("Door", "Hierarchy"), {camera.x, camera.y - 6});
    CHECK(world.Parent(world.Find("Door")) == kNoEntity);
    CHECK(engine::Length(world.WorldMatrix(world.Find("Door")).origin - place) < 0.001f);
    const std::string moved = user.Scene();
    engine::SceneFromText(moved, world);
    CHECK(user.Scene() == moved);
    CHECK(world.Parent(world.Find("Door")) == kNoEntity);
}

// --- Scripts, input and projects ---------------------------------------------

namespace {

// Real builds take a few seconds, however many frames that is.
void WaitForBuild(User& user) {
    const auto start = std::chrono::steady_clock::now();
    while (user.editor.build.IsRunning()) {
        user.Frames(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::minutes(2));
    }
    user.Frames(4);
}

void WriteText(const fs::path& file, const std::string& text) {
    std::string error;
    REQUIRE_MESSAGE(engine::WriteWholeFile(file, text, error), error);
    Touch(file);
}

std::string BuildErrors(const Editor& editor) {
    std::string text;
    for (const Console::Line& line : editor.console.Lines()) {
        if (line.fromBuild) {
            text += line.text + "\n";
        }
    }
    return text;
}

// A slot of the selected object.
engine::ScriptSlot* SlotOf(Editor& editor, const std::string& script) {
    auto* scripts = editor.world.TryGet<engine::Scripts>(editor.selected);
    return scripts ? scripts->Find(script) : nullptr;
}

} // namespace

TEST_CASE("the values of a script are changed in the Inspector") {
    User user;
    Editor& editor = user.editor;
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    user.Click("Add component", "Inspector");
    user.Click("Spin");
    REQUIRE(SlotOf(editor, "Spin") != nullptr);
    CHECK(SlotOf(editor, "Spin")->values.empty()); // the values of the code count
    user.Click("Add component", "Inspector");
    CHECK(user.IsOutside("Inspector", "Mover"));
    CHECK_FALSE(user.IsOutside("Inspector", "Spin")); // only one of each kind
    user.ClickAt({700, 5});                           // closes the menu
    const std::string before = user.Scene();

    const ImVec2 speed = user.Where("Speed", "Inspector");
    user.Drag(speed, {speed.x + 60, speed.y});
    REQUIRE(SlotOf(editor, "Spin")->values.contains("speed"));
    const float chosen = std::stof(SlotOf(editor, "Spin")->values["speed"]);
    CHECK(chosen > 45.0f);
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(user.Scene() == before);
    user.Press(kCtrl | ImGuiKey_Y);

    user.Click("Greeting", "Inspector");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type("Dobrý deň");
    user.Press(ImGuiKey_Enter);
    const std::string edited = user.Scene();

    // While playing, the same fields show and change the running script.
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    CHECK(editor.console.Lines().back().text.find("Dobrý deň") != std::string::npos);
    const float start = user.TransformOf("Cube").rotation.y;
    user.Frames(6);
    CHECK(user.TransformOf("Cube").rotation.y - start == doctest::Approx(chosen * 0.1f));
    const ImVec2 live = user.Where("Speed", "Inspector");
    user.Drag(live, {live.x - 100, live.y});
    const float fast = user.TransformOf("Cube").rotation.y;
    user.Frames(6);
    CHECK(user.TransformOf("Cube").rotation.y - fast < chosen * 0.1f);
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(editor.playing);
    CHECK(user.Scene() == edited); // Stop brings everything back

    // A script that is not in the code keeps its values.
    editor.world.Get<engine::Scripts>(editor.selected).list.push_back({"Ghost", {{"a", "1"}}});
    editor.edited = true;
    user.Frames(2);
    CHECK(user.Find("Ghost", "Inspector").has_value());
    user.Press(kCtrl | ImGuiKey_P);
    user.Frames(4);
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(SlotOf(editor, "Ghost") != nullptr);
    CHECK(SlotOf(editor, "Ghost")->values["a"] == "1");
}

TEST_CASE("keys are chosen in the Input panel and saved with the project") {
    User user;
    Editor& editor = user.editor;
    const fs::path file = user.project / "project.json";
    CHECK_FALSE(fs::exists(file)); // nothing was changed yet
    editor.panelToFront = "Input";
    user.Frames(4);
    user.Click("Jump###action", "Input");
    user.held = {"Left mouse button"}; // the click on the button is not the answer
    user.Click("Add a key", "Input");
    user.Frames(4);
    user.held = {};
    user.Frames(2);
    user.held = {"J"};
    user.Frames(2);
    user.held = {};
    const auto jump = [&]() -> const engine::InputAction& {
        const auto& actions = editor.project.input;
        const auto found = std::find_if(actions.begin(), actions.end(),
                                        [](const auto& action) { return action.name == "Jump"; });
        REQUIRE(found != actions.end());
        return *found;
    };
    REQUIRE(jump().bindings.size() == 3); // Space, a gamepad button, and now J
    CHECK(engine::ControlNames()[static_cast<std::size_t>(jump().bindings.back().control)] == "J");
    CHECK(editor.listening.action == -1);

    user.Frames(kUntilNoticed);
    CHECK(TextOf(file).find("\"J\": 1.0") != std::string::npos);
    editor.project.look.fog = false; // what the PS1 look panel does
    user.Frames(kUntilNoticed);
    CHECK(TextOf(file).find("\"fog\": false") != std::string::npos);

    // Another program changes the file, for example Git.
    std::string text = TextOf(file);
    text.replace(text.find("\"fog\": false"), 12, "\"fog\": true");
    WriteText(file, text);
    user.Frames(kUntilNoticed);
    CHECK(editor.project.look.fog);

    // A broken file is left alone, so that it can be repaired.
    WriteText(file, "{ broken");
    user.Frames(kUntilNoticed);
    editor.project.look.fog = false;
    user.Frames(kUntilNoticed);
    CHECK(TextOf(file) == "{ broken");
    WriteText(file, text);
    user.Frames(kUntilNoticed);
    CHECK(editor.project.look.fog);
    CHECK(jump().bindings.size() == 3);
}

TEST_CASE("the game only gets the keys while its panel is in use") {
    User user;
    Editor& editor = user.editor;
    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    user.held = {"D"};
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(editor.playing);
    user.Frames(4);
    CHECK(editor.gameInput.HasKeyboard());
    CHECK(editor.input.Value("Move right") == 1.0f);
    const std::size_t objects = editor.world.Roots().size();
    user.Press(kCtrl | ImGuiKey_D); // crouching and walking must not copy anything
    user.Press(ImGuiKey_Delete);
    CHECK(editor.world.Roots().size() == objects);

    user.Click("Cube", "Hierarchy");
    CHECK_FALSE(editor.gameInput.HasKeyboard());
    CHECK(editor.input.Value("Move right") == 0.0f);
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(editor.playing);
}

TEST_CASE("a new project is made, and its code built and played") {
    User user;
    Editor& editor = user.editor;
    editor.recentProjectsFile = user.project / "recent.txt";
    editor.gameLibrary.clear();
    CHECK(FolderForNewProjects(editor) == user.project.parent_path());
    editor.projectFolder = fs::path(TEST_ASSETS).parent_path(); // inside the engine
    CHECK(FolderForNewProjects(editor) ==
          fs::path(TEST_ASSETS).parent_path().parent_path().parent_path());
    editor.projectFolder = user.project;
    user.Menu("File", "New project...");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type("Tichý dom");
    user.Click("##folder");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type(engine::PathText(user.project));
    user.Click("Make project");
    const fs::path folder = user.project / fs::path(u8"Tichý dom");
    REQUIRE(editor.projectFolder == folder);
    CHECK(editor.project.name == "Tichý dom");
    CHECK(editor.sceneFile == folder / "scenes" / "start.scene");
    CHECK(editor.build.IsRunning()); // the example script
    user.Press(kCtrl | ImGuiKey_P); // waits for the build
    CHECK_FALSE(editor.playing);
    WaitForBuild(user);
    REQUIRE_MESSAGE(editor.playing, BuildErrors(editor));
    const float before = user.TransformOf("Cube").rotation.y;
    user.Frames(5);
    CHECK(user.TransformOf("Cube").rotation.y != before);
    user.Press(kCtrl | ImGuiKey_P);

    // A new script for the selected object.
    editor.selected = editor.world.Find("Cube");
    user.Frames(2);
    user.Menu("Create", "New script...");
    user.Type("red door");
    user.Click("Make script");
    const fs::path script = folder / "scripts" / "RedDoor.cpp";
    REQUIRE(fs::exists(script));
    CHECK(SlotOf(editor, "RedDoor") != nullptr);
    WaitForBuild(user);
    REQUIRE_MESSAGE(editor.module.FindScript("RedDoor") != nullptr, BuildErrors(editor));
    CHECK(BuildErrors(editor).empty()); // the new file has no warnings either
    CHECK(ProblemWithScriptName(editor, "RedDoor") != "");
    CHECK(ProblemWithScriptName(editor, "World") != "");
    CHECK(ProblemWithScriptName(editor, "2Fast") != "");
    CHECK(ProblemWithScriptName(editor, "Dvere") == "");

    // A mistake is shown in the Console, and the old code stays.
    const std::string good = TextOf(script);
    WriteText(script, good + "\nint wrong = nothing;\n");
    user.Frames(kUntilNoticed);
    CHECK(editor.codeOutdated);
    user.Click("Build###Build", "##MainMenuBar");
    REQUIRE(editor.build.IsRunning());
    WaitForBuild(user);
    CHECK(BuildErrors(editor).find("scripts/RedDoor.cpp, line ") != std::string::npos);
    CHECK(ImGui::FindWindowByName("Console")->DockTabIsVisible);
    CHECK(editor.module.FindScript("RedDoor") != nullptr);
    CHECK_FALSE(editor.playing);

    // Play builds the corrected file first.
    WriteText(script, good);
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(editor.playing);
    WaitForBuild(user);
    CHECK(editor.playing);
    CHECK(BuildErrors(editor).empty());
    user.Press(kCtrl | ImGuiKey_P);

    // Back to the first project, which asks to save the new script slot.
    OpenProject(editor, user.project);
    CHECK_FALSE(editor.module.IsLoaded());
    CHECK(RecentProjects(editor) == std::vector<fs::path>{user.project, folder});
    user.Menu("File", "Open project...");
    user.Click(engine::PathText(folder.filename()) + "##" + engine::PathText(folder));
    CHECK(editor.projectFolder == folder);
    CHECK_FALSE(editor.build.IsRunning()); // nothing has changed
    CHECK(editor.module.FindScript("RedDoor") != nullptr);
    CHECK_FALSE(MakeProject(editor, "Tichý dom", folder)); // never over another one
}

TEST_CASE("a project without any code becomes a game") {
    User user;
    Editor& editor = user.editor;
    const fs::path games = user.project / "my games";
    user.Menu("File", "Export game...");
    user.Click("Export");
    CHECK_FALSE(editor.exporting.IsRunning()); // there is no saved scene yet
    user.Press(ImGuiKey_Escape);
    CHECK(editor.dialog == Dialog::None);

    std::string error;
    REQUIRE_MESSAGE(SaveScene(editor.world, user.project / "scenes" / "a.scene", error), error);
    user.Frames(kUntilNoticed);
    user.Menu("File", "Export game...");
    user.Click("##game name");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type("a/b");
    user.Click("Export");
    CHECK(editor.dialog == Dialog::Export); // not a name for a file
    user.Click("##game name");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type("Tichý dom");
    user.Click("Start in full screen");
    user.Click("##folder");
    user.Press(kCtrl | ImGuiKey_A);
    user.Type(engine::PathText(games));
    user.Click("Export");
    REQUIRE(editor.exporting.IsRunning());
    const auto start = std::chrono::steady_clock::now();
    while (editor.exporting.IsRunning()) {
        user.Frames(1); // the editor stays usable
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::minutes(10));
    }
    user.Frames(4);
    CHECK_MESSAGE(editor.message.starts_with("Exported Tichý dom"), BuildErrors(editor));
    CHECK(fs::exists(ExportedGame(games, "Tichý dom")));

    // The choices are saved in the project, and the folder only on this computer.
    engine::Project saved;
    std::vector<std::string> warnings;
    REQUIRE(engine::ProjectFromText(TextOf(user.project / "project.json"), saved, error, warnings));
    CHECK(saved.name == "Tichý dom");
    CHECK_FALSE(saved.window.fullscreen);
    CHECK(TextOf(user.project / "project.json").find("my games") == std::string::npos);
    CHECK(FolderForExport(editor) == games);
}

TEST_CASE("changes survive a crash while playing") {
    User user;
    Editor& editor = user.editor;
    const fs::path scene = user.project / "scenes" / "room.scene";
    const fs::path copy = user.project / "build" / "recovery.txt";
    REQUIRE(SaveSceneAs(editor, scene));
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(fs::exists(copy)); // everything is saved
    user.Press(kCtrl | ImGuiKey_P);

    CreateObject(editor, NewObject::Cube);
    user.Frames(2);
    const std::string changed = user.Scene();
    user.Press(kCtrl | ImGuiKey_P);
    REQUIRE(fs::exists(copy));
    const std::string text = TextOf(copy);
    user.Press(kCtrl | ImGuiKey_P);
    CHECK_FALSE(fs::exists(copy)); // the game stopped normally

    // The editor closes while playing, and is started again.
    WriteText(copy, text);
    OpenProject(editor, user.project);
    user.Frames(4);
    REQUIRE(editor.dialog == Dialog::Recover);
    CHECK(editor.world.Find("Cube") == kNoEntity);
    user.Click("Bring them back");
    CHECK(user.Scene() == changed);
    CHECK(editor.sceneFile == scene);
    CHECK_FALSE(editor.history.IsSaved());
    CHECK_FALSE(fs::exists(copy));
    user.Press(kCtrl | ImGuiKey_Z);
    CHECK(editor.history.IsSaved());

    WriteText(copy, text);
    OpenProject(editor, user.project);
    user.Frames(4);
    user.Click("Throw them away");
    CHECK_FALSE(fs::exists(copy));
    CHECK(editor.world.Find("Cube") == kNoEntity);
}

TEST_CASE("the layout can be reset") {
    User user;
    ImGui::SetWindowPos("Scene", {10, 10});
    user.Menu("View", "Put all panels back");
    user.Frames(4);
    CHECK(ImGui::FindWindowByName("Scene")->DockIsActive);
    CHECK(ImGui::FindWindowByName("Console")->DockIsActive);
}

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(320, 240, "editor tests");
    if (!IsWindowReady()) {
        return 1;
    }
    const int result = doctest::Context(argc, argv).run();
    CloseWindow();
    return result;
}
