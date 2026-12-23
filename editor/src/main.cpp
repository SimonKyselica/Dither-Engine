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
#include "projects.h"

namespace fs = std::filesystem;

namespace {

struct Options {
    fs::path project;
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
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        const char* value = i + 1 < argc ? argv[++i] : nullptr;
        if (value && name == "--project") {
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
                         "Usage: editor [--project <folder>] [--scene <file>] [--play on|off]\n"
                         "              [--effects on|off] [--select <object or file>]\n"
                         "              [--camera x,y,z,yaw,pitch] [--frames <count>]\n"
                         "              [--screenshot <file.png>]\n");
            return false;
        }
    }
    if (!options.scene.empty()) {
        options.scene = fs::absolute(options.scene);
    }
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
    const std::string title =
        name + (unsaved ? "*" : "") + " - " + editor.project.name + " - Dither Engine";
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
    if (editor.dialog != Dialog::None) {
        return;
    }
    if (files.size() == 1 && IsProject(files.front())) {
        AskToSaveBefore(editor, [folder = files.front()](Editor& e) { OpenProject(e, folder); });
    } else {
        ImportFiles(editor, files);
    }
}

int RunEditor(const Options& options) {
    Editor editor;
    if (options.camera) {
        editor.camera.SetView(*options.camera);
    }
    engine::LoadBasicShapes(editor.renderer);
    const bool automatic = options.frameLimit > 0; // must not depend on, or change, anything
    fs::path project = options.project;
    if (!automatic) {
        editor.recentProjectsFile = fs::path(GetApplicationDirectory()) / "recent-projects.txt";
        const std::vector<fs::path> recent = RecentProjects(editor);
        if (project.empty() && !recent.empty()) {
            project = recent.front();
        }
    }
    OpenProject(editor, fs::absolute(project.empty() ? fs::path(DEFAULT_PROJECT) : project));
    if (!options.effects) {
        SetAllEffects(editor.project.look, false);
    }
    editor.saveSettings = !automatic;
    editor.openFiles = !automatic;
    editor.withSound = !automatic;

    bool sceneOpened = !editor.sceneFile.empty();
    if (!options.scene.empty()) {
        sceneOpened = OpenScene(editor, options.scene);
    }
    editor.selected = editor.world.Find(options.select);
    if (editor.selected == engine::kNoEntity && !options.select.empty()) {
        SelectFile(editor, engine::Asset(options.select));
    }
    editor.revealSelected = true;
    if (options.play) {
        StartPlaying(editor);
    }

    // Frames while the code is being built do not count.
    for (int frame = 1; !editor.quit; frame += editor.build.IsRunning() ? 0 : 1) {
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
        const bool lastFrame =
            automatic && frame >= options.frameLimit && !editor.build.IsRunning();
        if (lastFrame && !options.screenshot.empty()) {
            SaveScreenshot(options.screenshot);
        }
        EndDrawing();
        UpdateWindowTitle(editor);
        if (lastFrame) {
            break;
        }
    }
    return sceneOpened && !editor.codeOutdated ? 0 : 1;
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
