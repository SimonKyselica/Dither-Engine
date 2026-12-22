// The editor's window: options, menu bar, panel layout and main loop.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "engine/path_text.h"

#include "editor.h"
#include "hierarchy_panel.h"
#include "inspector_panel.h"
#include "look_panel.h"
#include "test_assets.h"

#include "imgui.h"
#include "imgui_internal.h" // DockBuilder, used for the default panel layout
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"

namespace fs = std::filesystem;

namespace {

struct Options {
    fs::path gameLibrary;
    fs::path scene = DEFAULT_SCENE;
    // For automatic checks: quit after this many frames, optionally saving a
    // picture of the last one.
    int frameLimit = 0;
    std::string screenshot;
    bool effects = true;
    bool play = false;
    std::optional<engine::CameraView> camera;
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
        } else if (value && name == "--scene") {
            options.scene = value;
        } else if (value && name == "--play") {
            options.play = std::string_view(value) != "off";
        } else if (engine::CameraView view;
                   value && name == "--camera" &&
                   std::sscanf(value, "%f,%f,%f,%f,%f", &view.position.x, &view.position.y,
                               &view.position.z, &view.yaw, &view.pitch) == 5) {
            options.camera = view;
        } else {
            std::fprintf(stderr,
                         "Usage: editor [--scene <file>] [--game <library>] [--play on|off]\n"
                         "              [--effects on|off] [--camera x,y,z,yaw,pitch]\n"
                         "              [--frames <count>] [--screenshot <file.png>]\n");
            return false;
        }
    }
    return true;
}

// Places the panels the first time. After that, ImGui remembers the user's own
// layout in a file.
void DrawDockSpace() {
    // Change this name when the default layout changes. Otherwise ImGui keeps
    // using the layout it saved earlier, and new panels float around loose.
    const ImGuiID dockSpace = ImGui::GetID("MainDockSpace3");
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
            ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.52f, nullptr, &right);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.18f, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Environment", rightBottom);
        ImGui::DockBuilderDockWindow("PS1 look", rightBottom);
        ImGui::DockBuilderDockWindow("Game code", bottom);
        ImGui::DockBuilderDockWindow("Scene", center);
        ImGui::DockBuilderFinish(dockSpace);
    }
    ImGui::DockSpaceOverViewport(dockSpace, viewport);
}

void DrawMenuBar(Editor& editor) {
    // ImGui turns Ctrl into Cmd on a Mac.
    constexpr ImGuiKeyChord kSave = ImGuiMod_Ctrl | ImGuiKey_S;
    constexpr ImGuiKeyChord kPlay = ImGuiMod_Ctrl | ImGuiKey_P;
    bool save = ImGui::Shortcut(kSave, ImGuiInputFlags_RouteGlobal);
    bool toggle = ImGui::Shortcut(kPlay, ImGuiInputFlags_RouteGlobal);

    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    if (ImGui::BeginMenu("File")) {
        save |= ImGui::MenuItem("Save scene", ImGui::GetKeyChordName(kSave), false, !editor.playing);
        if (ImGui::MenuItem("Go back to the saved scene")) {
            OpenScene(editor);
        }
        ImGui::EndMenu();
    }
    ImGui::BeginDisabled(!editor.module.GetGame());
    toggle |= ImGui::MenuItem(editor.playing ? "Stop" : "Play", ImGui::GetKeyChordName(kPlay));
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::TextDisabled("%s", editor.playing ? "Playing. Changes are undone when you press Stop."
                                             : editor.message.c_str());
    ImGui::EndMainMenuBar();

    if (save) {
        SaveScene(editor);
    }
    if (toggle) {
        editor.playing ? StopPlaying(editor) : StartPlaying(editor);
    }
}

void DrawGameCodePanel(Editor& editor) {
    ImGui::Begin("Game code");
    if (ImGui::Button("Reload")) {
        StopPlaying(editor);
        LoadGame(editor);
    }
    if (!editor.gameError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
        ImGui::TextWrapped("%s", editor.gameError.c_str());
        ImGui::PopStyleColor();
    } else if (editor.module.HasNewBuild()) {
        ImGui::TextUnformatted("A new build is ready. Press Reload to use it.");
    } else {
        ImGui::Text("Loaded: %s", engine::PathText(editor.gameLibrary.filename()).c_str());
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
        engine::PathText(fs::path(GetApplicationDirectory()) / "editor-layout.ini");
    // Automatic checks always use the default layout.
    io.IniFilename = options.frameLimit > 0 ? nullptr : layoutFile.c_str();

    int exitCode = 0;
    {
        Editor editor;
        editor.gameLibrary = options.gameLibrary;
        editor.sceneFile = options.scene;
        if (options.camera) {
            editor.camera.SetView(*options.camera);
        }
        SetAllEffects(editor.look, options.effects);
        CreateTestAssets(editor.renderer);
        const bool opened = OpenScene(editor);
        editor.selected = editor.world.Find("Cube");
        LoadGame(editor);
        if (options.play) {
            StartPlaying(editor);
        }

        for (int frame = 1; !WindowShouldClose(); ++frame) {
            if (editor.playing) {
                editor.module.GetGame()->OnUpdate(editor.world, GetFrameTime());
            }

            editor.camera.Update(editor.sceneHovered, GetFrameTime());

            BeginDrawing();
            ClearBackground(BLACK);
            rlImGuiBegin();
            DrawMenuBar(editor);
            DrawDockSpace();
            DrawHierarchyPanel(editor);
            DrawInspectorPanel(editor);
            DrawEnvironmentPanel(editor);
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
        exitCode = opened && editor.gameError.empty() ? 0 : 1;
    }

    rlImGuiShutdown();
    CloseWindow();
    return exitCode;
}
