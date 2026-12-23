#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "engine/pack.h"
#include "engine/project.h"

#include "game_build.h"

// Makes a game that runs without the editor:
//
//   on a Mac        <folder>/Sandbox.app
//   on Windows      <folder>/Sandbox/Sandbox.exe, game.data and licenses.txt
//
// Each system can only make games for itself.

// Returns what is wrong with the name of a file, or nullptr. Windows is the strictest,
// and a project should work on both systems.
const char* ProblemWithName(const std::string& name);

// The app, or the folder with the program.
std::filesystem::path ExportedGame(const std::filesystem::path& folder, const std::string& name);

// Whether there is something with this name that is no exported game. It is never
// replaced.
bool IsInTheWay(const std::filesystem::path& game);

// Every file that goes into the pack, except the project file: all scenes, models,
// pictures, materials and prefabs. A script can ask for any of them by name, so nobody
// knows which ones are never used.
std::vector<engine::PackedFile> AssetsOf(const std::filesystem::path& project);

struct ExportOrder {
    std::filesystem::path project;
    engine::Project settings;
    std::filesystem::path folder; // where the game should be
};

struct ExportResult {
    bool succeeded = false;
    float seconds = 0.0f;
    std::vector<BuildMessage> messages;
    std::filesystem::path game;
};

class GameExport {
public:
    // Returns false and explains why if there is no use in starting.
    bool Start(ExportOrder order, std::string& error);
    void Stop();

    bool IsRunning() const { return step_ != Step::None; }
    float Seconds() const { return build_.Seconds(); }

    // Call often. Returns the result once, when the game is ready.
    std::optional<ExportResult> Update();

private:
    enum class Step { None, Build, Sign };

    bool PutTogether(std::string& error);
    bool MoveIntoPlace(std::string& error);
    ExportResult Finish(const std::string& error);

    ExportOrder order_;
    Step step_ = Step::None;
    GameBuild build_;
    Process signing_; // only on a Mac
    ExportResult result_;
};
