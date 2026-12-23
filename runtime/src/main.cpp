// The start of every exported game. engine_add_game builds it together with the scripts.
//
// A player just opens it. Two options are for tests:
//   --check             looks whether everything is there, without opening a window
//   --picture <file>    plays for a second, saves a picture and quits

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <exception>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "raylib.h"
#include "rlgl.h"

#include "engine/files.h"
#include "engine/log.h"
#include "engine/pack.h"
#include "engine/path_text.h"
#include "engine/scene_file.h"

#include "game.h"
#include "program.h"
#include "screen.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

int errorCount = 0;

// raylib's normal messages, such as every loaded texture, help nobody here.
void ForwardRaylibLog(int level, const char* format, va_list arguments) {
    if (level < LOG_WARNING) {
        return;
    }
    char text[1024];
    std::vsnprintf(text, sizeof(text), format, arguments);
    level >= LOG_ERROR ? LogError(text) : LogWarning(text);
}

// Counts errors and, for real players, writes everything into a file.
void StartLog(const std::string& game, bool writeFile) {
    auto file = std::make_shared<std::ofstream>();
    if (const fs::path path = LogFile(game); writeFile && !path.empty()) {
        std::error_code ignored;
        fs::create_directories(path.parent_path(), ignored);
        file->open(path, std::ios::trunc);
    }
    SetLogHandler([file](LogLevel level, const std::string& text) {
        errorCount += level == LogLevel::Error ? 1 : 0;
        if (*file) {
            constexpr const char* kLabels[] = {"", "WARNING: ", "ERROR: "};
            *file << kLabels[static_cast<int>(level)] << text << std::endl;
        }
    });
}

// Returns what is wrong, or an empty text.
std::string ReadFiles(GameFiles& files) {
    std::string error;
    files.folder = "game"; // it does not exist: the pack takes its place
    if (!OpenPack(AssetPack(), files.folder, error)) {
        return error + "\nCopy the whole game again, with all of its files.";
    }
    std::vector<std::string> warnings;
    const std::string text = ReadWholeFile(files.folder / kProjectFile).value_or("");
    if (!ProjectFromText(text, files.project, error, warnings)) {
        return std::string(kProjectFile) + ": " + error;
    }
    files.scripts = detail::GameScripts();
    PrepareScripts(files.scripts, error);
    return error;
}

// For tests on computers without a graphics card.
std::string Check(const GameFiles& files) {
    World world;
    const std::string& scene = files.project.startScene;
    const SceneLoadResult result = LoadScene(files.folder / PathFromText(scene), world);
    if (!result.Ok()) {
        return scene + ": " + result.error;
    }
    for (auto [entity, scripts] : world.View<Scripts>().each()) {
        for (const ScriptSlot& slot : scripts.list) {
            if (std::none_of(files.scripts.begin(), files.scripts.end(),
                             [&](const ScriptType& type) { return type.name == slot.type; })) {
                return "There is no script called " + slot.type + ".";
            }
        }
    }
    std::printf("%s is complete: %d scripts, starts with %s\n", files.project.name.c_str(),
                static_cast<int>(files.scripts.size()), scene.c_str());
    return {};
}

void SavePicture(const std::string& file) {
    rlDrawRenderBatchActive();
    const Image image = LoadImageFromScreen();
    ExportImage(image, file.c_str());
    UnloadImage(image);
}

int Play(const GameFiles& files, std::string problem, const std::string& picture) {
    if (!OpenWindow(files.project.name, files.project.window)) {
        LogError("Cannot open a window. The game needs OpenGL 3.3.");
        return 1;
    }
    if (problem.empty()) {
        Game game(files);
        if (picture.empty()) {
            game.OpenSpeakers();
        }
        problem = game.Start();
        for (int frame = 1; problem.empty() && !WindowShouldClose() && !game.WantsToQuit();
             ++frame) {
            // After a pause, such as moving the window, do not jump far ahead.
            game.Frame(picture.empty() ? std::min(GetFrameTime(), 0.1f) : 1.0f / 60.0f);
            if (!picture.empty() && frame == 60) {
                SavePicture(picture);
                break;
            }
        }
    }
    if (!problem.empty()) {
        LogError(problem);
        if (picture.empty()) {
            ShowProblem(problem);
        }
    }
    CloseWindow();
    return errorCount == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::vector<std::string_view> options(argv + 1, argv + argc);
    const bool check = options.size() == 1 && options[0] == "--check";
    const std::string picture(options.size() == 2 && options[0] == "--picture" ? options[1] : "");

    GameFiles files;
    std::string problem = ReadFiles(files);
    StartLog(files.project.name, !check && picture.empty());
    SetTraceLogCallback(ForwardRaylibLog);
    if (check) {
        problem = problem.empty() ? Check(files) : problem;
        if (!problem.empty()) {
            LogError(problem);
        }
        return problem.empty() ? 0 : 1;
    }
    return Play(files, std::move(problem), picture);
}
