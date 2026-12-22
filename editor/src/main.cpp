// Opens the editor's window and keeps it running.

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"
#include "rlgl.h"

#include "engine/basic_shapes.h"
#include "engine/log.h"
#include "engine/path_text.h"

#include "assets.h"
#include "editor_ui.h"
#include "look_panel.h"

namespace fs = std::filesystem;

namespace {

struct Options {
    fs::path gameLibrary;
    fs::path project = DEFAULT_PROJECT;
    fs::path scene;
    // For automatic checks: quit after this many frames, optionally saving a
    // picture of the last one.
    int frameLimit = 0;
    std::string screenshot;
    std::string select;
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
        } else if (value && name == "--project") {
            options.project = value;
        } else if (value && name == "--scene") {
            options.scene = value;
        } else if (value && name == "--frames") {
            options.frameLimit = std::atoi(value);
        } else if (value && name == "--screenshot") {
            options.screenshot = value;
        } else if (value && name == "--select") {
            options.select = value;
        } else if (value && name == "--effects") {
            options.effects = std::string_view(value) != "off";
        } else if (value && name == "--play") {
            options.play = std::string_view(value) != "off";
        } else if (engine::CameraView view;
                   value && name == "--camera" &&
                   std::sscanf(value, "%f,%f,%f,%f,%f", &view.position.x, &view.position.y,
                               &view.position.z, &view.yaw, &view.pitch) == 5) {
            options.camera = view;
        } else {
            std::fprintf(stderr,
                         "Usage: editor [--project <folder>] [--scene <file>] [--game <library>]\n"
                         "              [--play on|off] [--effects on|off] [--select <object or file>]\n"
                         "              [--camera x,y,z,yaw,pitch] [--frames <count>]\n"
                         "              [--screenshot <file.png>]\n");
            return false;
        }
    }
    if (options.scene.empty()) {
        options.scene = options.project / "scenes" / "test_room.scene";
    }
    options.scene = fs::absolute(options.scene);
    return true;
}

// Sends raylib's problems to the Console. Its normal messages, such as every
// loaded texture, stay in the terminal.
void ForwardRaylibLog(int level, const char* format, va_list arguments) {
    char text[1024];
    std::vsnprintf(text, sizeof(text), format, arguments);
    if (level >= LOG_ERROR) {
        engine::LogError(text);
    } else if (level == LOG_WARNING) {
        engine::LogWarning(text);
    } else {
        std::printf("INFO: %s\n", text);
    }
}

void UpdateWindowTitle(const Editor& editor) {
    static std::string shown;
    const std::string name = editor.sceneFile.empty()
                                 ? "New scene"
                                 : engine::PathText(editor.sceneFile.filename());
    const bool unsaved = editor.edited || !editor.history.IsSaved();
    const std::string title = name + (unsaved ? "*" : "") + " - Dither Engine";
    if (title != shown) {
        SetWindowTitle(title.c_str());
        shown = title;
    }
}

void SaveScreenshot(const std::string& file) {
    rlDrawRenderBatchActive();
    const Image image = LoadImageFromScreen();
    ExportImage(image, file.c_str());
    UnloadImage(image);
}

// Files that were dragged onto the window from the Finder or the Explorer.
void TakeDroppedFiles(Editor& editor) {
    if (!IsFileDropped()) {
        return;
    }
    const FilePathList dropped = LoadDroppedFiles();
    std::vector<fs::path> files;
    for (unsigned int i = 0; i < dropped.count; ++i) {
        files.push_back(engine::PathFromText(dropped.paths[i]));
    }
    UnloadDroppedFiles(dropped);
    if (editor.dialog == Dialog::None) {
        ImportFiles(editor, files);
    }
}

int RunEditor(const Options& options) {
    Editor editor;
    editor.gameLibrary = options.gameLibrary;
    if (options.camera) {
        editor.camera.SetView(*options.camera);
    }
    SetAllEffects(editor.look, options.effects);
    engine::LoadBasicShapes(editor.renderer);
    OpenProject(editor, fs::absolute(options.project));

    NewScene(editor); // something to show if the scene file has a problem
    const bool gameLoaded = LoadGame(editor);
    const bool sceneOpened = OpenScene(editor, options.scene);
    editor.selected = editor.world.Find(options.select);
    if (editor.selected == engine::kNoEntity && !options.select.empty()) {
        SelectFile(editor, engine::Asset(options.select));
    }
    editor.revealSelected = true;
    if (options.play) {
        StartPlaying(editor);
    }

    for (int frame = 1; !editor.quit; ++frame) {
        if (WindowShouldClose()) {
            if (editor.dialog == Dialog::None) {
                AskToSaveBefore(editor, [](Editor& e) { e.quit = true; });
            }
        }
        TakeDroppedFiles(editor);
        UpdateGame(editor, GetFrameTime());
        editor.camera.Update(editor.sceneHovered && editor.dialog == Dialog::None, GetFrameTime());

        BeginDrawing();
        ClearBackground(BLACK);
        rlImGuiBegin();
        DrawEditor(editor);
        rlImGuiEnd();
        const bool lastFrame = options.frameLimit > 0 && frame >= options.frameLimit;
        if (lastFrame && !options.screenshot.empty()) {
            SaveScreenshot(options.screenshot);
        }
        EndDrawing();
        UpdateWindowTitle(editor);
        if (lastFrame) {
            break;
        }
    }
    return gameLoaded && sceneOpened ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!ParseOptions(argc, argv, options)) {
        return 2;
    }

    SetTraceLogCallback(ForwardRaylibLog);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(1400, 840, "Dither Engine");
    if (!IsWindowReady()) {
        return 1;
    }
    if (options.frameLimit == 0) {
        MaximizeWindow(); // fits every screen, unlike any fixed size
    }
    SetExitKey(KEY_NULL); // Escape must not close the editor.

    rlImGuiSetup(true);
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true; // dragging in the scene is not moving the panel
    const std::string layoutFile =
        engine::PathText(fs::path(GetApplicationDirectory()) / "editor-layout.ini");
    // Automatic checks always use the default layout.
    io.IniFilename = options.frameLimit > 0 ? nullptr : layoutFile.c_str();

    const int exitCode = RunEditor(options);

    rlImGuiShutdown();
    CloseWindow();
    return exitCode;
}
