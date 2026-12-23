#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "engine/log.h"

#include "background_process.h"

// Builds the scripts of a project. CMake and the compiler do the work, in the
// background.

enum class BuildKind {
    ForEditor, // a library that the editor can load
    Exported   // a program with the engine in it, for players
};

// --- Where things are.

// A project without a CMakeLists.txt has no code, which is fine.
bool HasCode(const std::filesystem::path& project);
std::filesystem::path GameLibraryOf(const std::filesystem::path& project);
#if defined(__APPLE__)
inline constexpr const char* kOldestMacOS = "11.0"; // that exported games run on
#endif
std::filesystem::path ExportedProgramOf(const std::filesystem::path& project);

// Each system and each kind has a folder of its own inside the project's build folder.
std::filesystem::path BuildFolder(const std::filesystem::path& project, BuildKind kind);

// Whether something changed since the last successful build: a script, or the
// engine itself.
bool IsCodeOutdated(const std::filesystem::path& project);

// --- What the compiler said.

struct BuildMessage {
    engine::LogLevel level = engine::LogLevel::Error;
    std::string text;
    std::filesystem::path file; // where the mistake is, if that is known
};

// Finds the errors and warnings in everything that was printed.
std::vector<BuildMessage> ReadBuildOutput(const std::vector<std::string>& lines,
                                          const std::filesystem::path& project, bool failed);

// --- Building.

struct BuildResult {
    bool succeeded = false;
    float seconds = 0.0f;
    std::vector<BuildMessage> messages;
};

class GameBuild {
public:
    // Returns false and explains why if CMake cannot be started.
    bool Start(const std::filesystem::path& project, std::string& error,
               BuildKind kind = BuildKind::ForEditor);
    void Stop() { process_.Stop(); running_ = false; }

    bool IsRunning() const { return running_; }
    float Seconds() const;

    // Call often. Returns the result once, when the build has ended.
    std::optional<BuildResult> Update();

private:
    bool StartCompiling(std::string& error);

    std::filesystem::path project_;
    BuildKind kind_ = BuildKind::ForEditor;
    std::filesystem::path folder_;
    Process process_;
    std::vector<std::string> output_;
    std::string configured_; // to write when CMake is done; empty while compiling
    bool running_ = false;
    std::chrono::steady_clock::time_point started_;
    std::filesystem::file_time_type startTime_; // on the clock that files use
};
