// Milestone 1 editor: shows a test room in the PS1 style and runs a game
// library. The real editor panels arrive in milestone 3.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

#include "engine/game_module.h"
#include "engine/renderer.h"
#include "engine/world.h"

#include "fly_camera.h"
#include "look_panel.h"
#include "test_room.h"

#include "imgui.h"
#include "imgui_internal.h" // DockBuilder, used for the default panel layout
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"

namespace fs = std::filesystem;

namespace {

struct Options {
    fs::path gameLibrary;
    // For automatic checks: quit after this many frames, optionally saving a
    // picture of the last one.
    int frameLimit = 0;
    std::string screenshot;
    bool effects = true;
    engine::CameraView camera = TestRoomCamera();
};

struct Editor {
    engine::World world;
    // Declared after the world, so it is destroyed first.
    engine::GameModule module;
    engine::Renderer renderer;
    engine::RenderSettings look;
    engine::RenderStats stats;
    FlyCamera camera{TestRoomCamera()};
    bool sceneHovered = false;
    engine::Entity selected = engine::kNoEntity;
    fs::path gameLibrary;
    std::string gameError;
    bool runGame = true;
};

bool ParseOptions(int argc, char** argv, Options& options) {
    options.gameLibrary = fs::path(GetApplicationDirectory()) / DEFAULT_GAME_LIBRARY;
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        const char* value = i + 1 < argc ? argv[++i] : nullptr;
        if (value && name == "--game") {
            options.gameLibrary = value;
        } else if (value && name == "--frames") {
            options.frameLimit = std::atoi(value);
        } else if (value && name == "--screenshot") {
            options.screenshot = value;
        } else if (value && name == "--effects") {
            options.effects = std::string_view(value) != "off";
        } else if (value && name == "--camera" &&
                   std::sscanf(value, "%f,%f,%f,%f,%f", &options.camera.position.x,
                               &options.camera.position.y, &options.camera.position.z,
                               &options.camera.yaw, &options.camera.pitch) == 5) {
            // sscanf has already stored the numbers.
        } else {
            std::fprintf(stderr, "Usage: editor [--game <library>] [--frames <count>] "
                                 "[--screenshot <file.png>] [--effects on|off] "
                                 "[--camera x,y,z,yaw,pitch]\n");
            return false;
        }
    }
    return true;
}

void LoadGame(Editor& editor) {
    if (editor.module.Load(editor.gameLibrary, editor.gameError)) {
        editor.module.GetGame()->OnStart(editor.world);
    } else {
        TraceLog(LOG_ERROR, "%s", editor.gameError.c_str());
    }
}

// Places the panels the first time. After that, ImGui remembers the user's own
// layout in a file.
void DrawDockSpace() {
    // Change this name when the default layout changes. Otherwise ImGui keeps
    // using the layout it saved earlier, and new panels float around loose.
    const ImGuiID dockSpace = ImGui::GetID("MainDockSpace2");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (!ImGui::DockBuilderGetNode(dockSpace)) {
        ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockSpace, viewport->WorkSize);
        ImGuiID center = dockSpace;
        const ImGuiID left =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
        ImGuiID right =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.3f, nullptr, &center);
        const ImGuiID rightBottom =
            ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.68f, nullptr, &right);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.18f, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("PS1 look", rightBottom);
        ImGui::DockBuilderDockWindow("Game code", bottom);
        ImGui::DockBuilderDockWindow("Scene", center);
        ImGui::DockBuilderFinish(dockSpace);
    }
    ImGui::DockSpaceOverViewport(dockSpace, viewport);
}

void DrawHierarchyPanel(Editor& editor) {
    ImGui::Begin("Hierarchy");
    for (auto [entity, name] : editor.world.View<engine::Name>().each()) {
        // Two entities may share a name, so give ImGui the unique ID as well.
        ImGui::PushID(static_cast<int>(entity));
        if (ImGui::Selectable(name.value.c_str(), entity == editor.selected)) {
            editor.selected = entity;
        }
        ImGui::PopID();
    }
    ImGui::End();
}

void DrawInspectorPanel(Editor& editor) {
    ImGui::Begin("Inspector");
    if (editor.world.IsValid(editor.selected)) {
        auto& transform = editor.world.Get<engine::Transform>(editor.selected);
        ImGui::SeparatorText(editor.world.Get<engine::Name>(editor.selected).value.c_str());
        ImGui::DragFloat3("Position", &transform.position.x, 0.05f);
        ImGui::DragFloat3("Rotation", &transform.rotation.x, 1.0f);
        ImGui::DragFloat3("Scale", &transform.scale.x, 0.05f);
        if (auto* object = editor.world.TryGet<engine::MeshRenderer>(editor.selected)) {
            ImGui::ColorEdit3("Tint", &object->tint.x);
            ImGui::Checkbox("Lit", &object->lit);
        }
        if (auto* light = editor.world.TryGet<engine::Light>(editor.selected)) {
            ImGui::ColorEdit3("Colour", &light->color.x);
            ImGui::DragFloat("Intensity", &light->intensity, 0.02f, 0.0f, 20.0f);
            ImGui::DragFloat("Range", &light->range, 0.05f, 0.1f, 100.0f);
        }
    } else {
        ImGui::TextDisabled("Select an entity in the Hierarchy.");
    }
    ImGui::End();
}

void DrawGameCodePanel(Editor& editor) {
    ImGui::Begin("Game code");
    if (ImGui::Button("Reload")) {
        LoadGame(editor);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Run", &editor.runGame);

    if (!editor.gameError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
        ImGui::TextWrapped("%s", editor.gameError.c_str());
        ImGui::PopStyleColor();
    } else if (editor.module.HasNewBuild()) {
        ImGui::TextUnformatted("A new build is ready. Press Reload to use it.");
    } else {
        ImGui::Text("Loaded: %s", editor.gameLibrary.filename().string().c_str());
    }
    ImGui::End();
}

// The largest size with the right shape that fits in the panel.
ImVec2 FitPicture(const engine::RenderSettings& look, ImVec2 panel, float pixelsPerPoint) {
    const auto width = static_cast<float>(look.width);
    const auto height = static_cast<float>(look.height);
    float scale = std::min(panel.x / width, panel.y / height) * pixelsPerPoint;
    if (look.lowResolution && scale > 1.0f) {
        // Whole numbers only, so that all the big pixels are the same size.
        scale = std::floor(scale);
    }
    return {width * scale / pixelsPerPoint, height * scale / pixelsPerPoint};
}

void DrawScenePanel(Editor& editor) {
    ImGui::Begin("Scene");
    const auto& stats = editor.stats;
    ImGui::Text("%d FPS | %d objects, %d skipped | %d triangles", GetFPS(), stats.drawn,
                stats.skipped, stats.triangles);
    ImGui::TextDisabled("Hold the right mouse button: look, W A S D move, Q E down/up, "
                        "Shift fast, wheel speed");

    // High-resolution screens have several real pixels per layout point.
    const float pixelsPerPoint = std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
    const ImVec2 panel = ImGui::GetContentRegionAvail();
    const ImVec2 size = FitPicture(editor.look, panel, pixelsPerPoint);
    if (size.x >= 1.0f && size.y >= 1.0f) {
        editor.stats = editor.renderer.Render(editor.world, editor.camera.View(), editor.look,
                                              static_cast<int>(size.x * pixelsPerPoint),
                                              static_cast<int>(size.y * pixelsPerPoint));
        const ImVec2 corner = ImGui::GetCursorPos();
        ImGui::SetCursorPos({corner.x + std::floor((panel.x - size.x) * 0.5f),
                             corner.y + std::floor((panel.y - size.y) * 0.5f)});
        // Swapping top and bottom flips the picture the right way up.
        ImGui::Image(static_cast<ImTextureID>(editor.renderer.OutputTexture()), size, {0, 1},
                     {1, 0});
        editor.sceneHovered = ImGui::IsItemHovered();
    } else {
        editor.sceneHovered = false;
    }
    ImGui::End();
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!ParseOptions(argc, argv, options)) {
        return 2;
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(1400, 860, "EPSX");
    if (!IsWindowReady()) {
        return 1;
    }
    SetExitKey(KEY_NULL); // Escape must not close the editor.

    rlImGuiSetup(true);
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    const std::string layoutFile =
        (fs::path(GetApplicationDirectory()) / "editor-layout.ini").string();
    // Automatic checks always use the default layout.
    io.IniFilename = options.frameLimit > 0 ? nullptr : layoutFile.c_str();

    int exitCode = 0;
    {
        Editor editor;
        editor.gameLibrary = options.gameLibrary;
        editor.camera.SetView(options.camera);
        SetAllEffects(editor.look, options.effects);
        BuildTestRoom(editor.world, editor.renderer);
        editor.selected = editor.world.Find("Cube");
        LoadGame(editor);

        for (int frame = 1; !WindowShouldClose(); ++frame) {
            if (editor.runGame && editor.module.GetGame()) {
                editor.module.GetGame()->OnUpdate(editor.world, GetFrameTime());
            }

            editor.camera.Update(editor.sceneHovered, GetFrameTime());

            BeginDrawing();
            ClearBackground(BLACK);
            rlImGuiBegin();
            DrawDockSpace();
            DrawHierarchyPanel(editor);
            DrawInspectorPanel(editor);
            DrawGameCodePanel(editor);
            DrawLookPanel(editor.look);
            DrawScenePanel(editor);
            rlImGuiEnd();

            const bool lastFrame = options.frameLimit > 0 && frame >= options.frameLimit;
            if (lastFrame && !options.screenshot.empty()) {
                rlDrawRenderBatchActive();
                const Image image = LoadImageFromScreen();
                ExportImage(image, options.screenshot.c_str());
                UnloadImage(image);
            }
            EndDrawing();
            if (lastFrame) {
                break;
            }
        }
        exitCode = editor.gameError.empty() ? 0 : 1;
    }

    rlImGuiShutdown();
    CloseWindow();
    return exitCode;
}
