// Milestone 0 editor: a window with dockable panels that runs a game library.
// The real editor panels arrive in milestone 3.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

#include "engine/game_module.h"
#include "engine/world.h"

#include "imgui.h"
#include "imgui_internal.h" // DockBuilder, used for the default panel layout
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"

namespace fs = std::filesystem;

namespace {

constexpr int kGameWidth = 320;
constexpr int kGameHeight = 240;

struct Options {
    fs::path gameLibrary;
    // For automatic checks: quit after this many frames, optionally saving a
    // picture of the last one.
    int frameLimit = 0;
    std::string screenshot;
};

struct Editor {
    engine::World world;
    // Declared after the world, so it is destroyed first.
    engine::GameModule module;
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
        } else {
            std::fprintf(stderr, "Usage: editor [--game <library>] [--frames <count>] "
                                 "[--screenshot <file.png>]\n");
            return false;
        }
    }
    return true;
}

void CreateTestScene(Editor& editor) {
    editor.selected = editor.world.CreateEntity("Cube");
    const engine::Entity satellite = editor.world.CreateEntity("Satellite");
    editor.world.Get<engine::Transform>(satellite).scale = {0.5f, 0.5f, 0.5f};
}

void LoadGame(Editor& editor) {
    if (editor.module.Load(editor.gameLibrary, editor.gameError)) {
        editor.module.GetGame()->OnStart(editor.world);
    } else {
        TraceLog(LOG_ERROR, "%s", editor.gameError.c_str());
    }
}

void DrawWorld(Editor& editor, const RenderTexture2D& target) {
    const Camera3D camera = {
        .position = {3.2f, 2.6f, 3.2f},
        .target = {0.0f, 0.0f, 0.0f},
        .up = {0.0f, 1.0f, 0.0f},
        .fovy = 55.0f,
        .projection = CAMERA_PERSPECTIVE,
    };

    BeginTextureMode(target);
    ClearBackground({24, 22, 34, 255});
    BeginMode3D(camera);
    DrawGrid(10, 1.0f);
    for (auto [entity, transform] : editor.world.View<engine::Transform>().each()) {
        const auto& [position, rotation, scale] = transform;
        rlPushMatrix();
        rlTranslatef(position.x, position.y, position.z);
        rlRotatef(rotation.y, 0.0f, 1.0f, 0.0f);
        rlRotatef(rotation.x, 1.0f, 0.0f, 0.0f);
        rlRotatef(rotation.z, 0.0f, 0.0f, 1.0f);
        rlScalef(scale.x, scale.y, scale.z);
        DrawCube({0.0f, 0.0f, 0.0f}, 1.0f, 1.0f, 1.0f, {168, 72, 56, 255});
        DrawCubeWires({0.0f, 0.0f, 0.0f}, 1.0f, 1.0f, 1.0f, {240, 200, 150, 255});
        rlPopMatrix();
    }
    EndMode3D();
    EndTextureMode();
}

// Places the panels the first time. After that, ImGui remembers the user's own
// layout in a file.
void DrawDockSpace() {
    const ImGuiID dockSpace = ImGui::GetID("MainDockSpace");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (!ImGui::DockBuilderGetNode(dockSpace)) {
        ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockSpace, viewport->WorkSize);
        ImGuiID center = dockSpace;
        const ImGuiID left =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
        const ImGuiID right =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28f, nullptr, &center);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.22f, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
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

void DrawScenePanel(const RenderTexture2D& target) {
    ImGui::Begin("Scene");
    rlImGuiImageRenderTextureFit(&target, true);
    ImGui::End();
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!ParseOptions(argc, argv, options)) {
        return 2;
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(1280, 720, "Retro Engine");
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

    const RenderTexture2D sceneTexture = LoadRenderTexture(kGameWidth, kGameHeight);

    int exitCode = 0;
    {
        Editor editor;
        editor.gameLibrary = options.gameLibrary;
        CreateTestScene(editor);
        LoadGame(editor);

        for (int frame = 1; !WindowShouldClose(); ++frame) {
            if (editor.runGame && editor.module.GetGame()) {
                editor.module.GetGame()->OnUpdate(editor.world, GetFrameTime());
            }

            DrawWorld(editor, sceneTexture);

            BeginDrawing();
            ClearBackground(BLACK);
            rlImGuiBegin();
            DrawDockSpace();
            DrawHierarchyPanel(editor);
            DrawInspectorPanel(editor);
            DrawGameCodePanel(editor);
            DrawScenePanel(sceneTexture);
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

    UnloadRenderTexture(sceneTexture);
    rlImGuiShutdown();
    CloseWindow();
    return exitCode;
}
