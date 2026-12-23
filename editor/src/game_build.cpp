#include "game_build.h"

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <system_error>
#include <utility>

#include "engine/files.h"
#include "engine/path_text.h"

namespace fs = std::filesystem;

using engine::LogLevel;
using engine::PathFromText;
using engine::PathText;

namespace {

// --- Files ------------------------------------------------------------------
//
// The editor remembers how it was built itself (see editor/CMakeLists.txt). Games
// are built with the same tools. Exported ones are always Release builds, however the
// editor was built.
constexpr const char* kExportConfig = "Release";

const char* ConfigOf(BuildKind kind) {
    return kind == BuildKind::Exported ? kExportConfig : BUILD_CONFIG;
}

// These two are empty or short files that only the editor reads.
fs::path ConfiguredFile(const fs::path& folder) {
    return folder / "configured.txt"; // what CMake knows about the project
}
fs::path BuiltFile(const fs::path& folder) {
    return folder / ("built-" BUILD_CONFIG ".txt"); // its time is what matters
}

std::string CMake() {
    // A newer version may have been installed somewhere else since then.
    std::error_code ignored;
    return fs::exists(PathFromText(BUILD_CMAKE), ignored) ? BUILD_CMAKE : "cmake";
}

std::vector<std::string> ConfigureCommand(const fs::path& code, const fs::path& folder,
                                          BuildKind kind) {
    const bool exported = kind == BuildKind::Exported;
    std::vector<std::string> command = {
        CMake(), "-S", PathText(code), "-B", PathText(folder), "-G", BUILD_GENERATOR,
        std::string("-DDitherEngine_DIR=") +
            (exported ? BUILD_STANDALONE_PACKAGE : BUILD_ENGINE_PACKAGE)};
    const auto add = [&command](const std::string& option, const std::string& value) {
        if (!value.empty()) {
            command.push_back(option + value);
        }
    };
    // Some build tools keep Debug and Release apart by themselves. This is for others.
    add("-DCMAKE_BUILD_TYPE=", BUILD_NEEDS_TYPE ? ConfigOf(kind) : "");
#if defined(__APPLE__)
    // The players do not all have the newest macOS. This is the first one for Macs with
    // Apple chips.
    add("-DCMAKE_OSX_DEPLOYMENT_TARGET=", exported ? kOldestMacOS : "");
#endif
    add("-A", BUILD_GENERATOR_PLATFORM);
    add("-DCMAKE_GENERATOR_INSTANCE=", BUILD_GENERATOR_INSTANCE);
    add("-DCMAKE_MAKE_PROGRAM=", BUILD_MAKE_PROGRAM);
    add("-DCMAKE_CXX_COMPILER=", BUILD_COMPILER);
    return command;
}

// The names of all scripts, and the text of CMakeLists.txt. Visual Studio reads its
// list of files before CMake can update it. So when this changes, CMake has to run
// before the build and not as a part of it.
std::string CodeList(const fs::path& project) {
    std::vector<std::string> names;
    std::error_code error;
    fs::recursive_directory_iterator entry(project / "scripts", error);
    for (const fs::recursive_directory_iterator end; !error && entry != end;
         entry.increment(error)) {
        if (entry->path().extension() == ".cpp") {
            names.push_back(engine::GenericPathText(entry->path().lexically_relative(project)));
        }
    }
    std::sort(names.begin(), names.end());
    std::string text;
    for (const std::string& name : names) {
        text += name + "\n";
    }
    return text + engine::ReadWholeFile(project / "CMakeLists.txt").value_or("");
}

// A project without scripts has no CMakeLists.txt either, but it can be exported. It
// borrows the file of a new project.
fs::path CodeFolder(const fs::path& project, const fs::path& folder, std::string& error) {
    if (HasCode(project)) {
        return project;
    }
    const fs::path code = folder / "no-scripts";
    const auto text = engine::ReadWholeFile(PathFromText(TEMPLATE_FOLDER) / "CMakeLists.txt");
    return text && engine::WriteWholeFile(code / "CMakeLists.txt", *text, error) ? code
                                                                                 : fs::path();
}

std::string OneText(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line + "\n";
    }
    return text;
}

// The time of the newest file, also counting the folders themselves: those change
// when a file is added or deleted.
fs::file_time_type NewestCode(const fs::path& project) {
    fs::file_time_type newest = fs::file_time_type::min();
    std::error_code error;
    const auto look = [&](const fs::path& path) {
        const auto time = fs::last_write_time(path, error);
        if (!error) {
            newest = std::max(newest, time);
        }
    };
    look(project / "CMakeLists.txt");
    look(project / "scripts");
    look(PathFromText(BUILD_ENGINE_LIBRARY));
    fs::recursive_directory_iterator entry(project / "scripts", error);
    for (const fs::recursive_directory_iterator end; !error && entry != end;
         entry.increment(error)) {
        std::error_code ignored;
        const auto time = entry->last_write_time(ignored);
        if (!ignored) {
            newest = std::max(newest, time);
        }
    }
    return newest;
}

// --- Messages ---------------------------------------------------------------

struct Place {
    fs::path file;
    std::string line;
};

bool IsInside(const fs::path& file, const fs::path& folder) {
    const fs::path relative = file.lexically_normal().lexically_relative(folder.lexically_normal());
    return !relative.empty() && *relative.begin() != "..";
}

// The script that a compiler means. Windows can write one path in several ways, for
// example with short names such as SIMON~1, or without accents.
fs::path FindInProject(const fs::path& file, const fs::path& project) {
    if (IsInside(file, project)) {
        return file;
    }
    fs::path script;
    for (const fs::path& part : file) {
        if (part == "scripts") {
            script = project / part;
        } else if (!script.empty()) {
            script /= part;
        }
    }
    std::error_code ignored;
    return !script.empty() && fs::is_regular_file(script, ignored) ? script : file;
}

// "scripts/Door.cpp, line 12"
std::string Describe(const Place& place, const fs::path& project) {
    const fs::path file = IsInside(place.file, project)
                              ? place.file.lexically_normal().lexically_relative(
                                    project.lexically_normal())
                              : place.file.filename();
    return engine::GenericPathText(file) + ", line " + place.line;
}

} // namespace

std::vector<BuildMessage> ReadBuildOutput(const std::vector<std::string>& lines,
                                          const fs::path& project, bool failed) {
    // /game/scripts/Door.cpp:12:5: error: use of undeclared identifier 'spede'
    static const std::regex clang(R"(^(.+?):(\d+):(?:\d+:)? (fatal error|error|warning|note): (.*)$)");
    // C:\game\scripts\Door.cpp(12,5): error C2065: 'spede': undeclared identifier [C:\...]
    static const std::regex visualStudio(
        R"(^\s*(?:\d+>)?\s*(.+?)\((\d+)((?:,\d+)*)\)\s*:\s+(fatal error|error|warning|note|message)\s*(?:([A-Z]+\d+)\s*)?:\s*(.*?)(?:\s+\[[^\]]*\])?$)");
    // C:\game\scripts\Door.cpp(31,1):  (what it says there follows on the next line)
    static const std::regex position(R"(^\s*(.+?)\((\d+)(?:,\d+)*\):\s*$)");
    // Door.obj : error LNK2019: unresolved external symbol ... [C:\...]
    static const std::regex tool(
        R"(^\s*(?:\d+>)?\s*(.*?)\s*:\s+(?:fatal )?error ([A-Z]+\d+)\s*:\s*(.*?)(?:\s+\[[^\]]*\])?$)");
    //   "Door::Open()", referenced from:
    static const std::regex undefined(R"re(^\s+"(.+)", referenced from:$)re");
    // CMake Error at CMakeLists.txt:9 (find_package):
    static const std::regex cmake(R"(^CMake Error(?: at (.+?):(\d+))?.*:\s*(.*)$)");

    std::vector<BuildMessage> messages;
    bool lastIsElsewhere = false; // the last message is about a file of the engine
    std::string lastPosition;     // of Visual Studio's last message
    bool lastWasAdded = false;
    const auto add = [&messages](BuildMessage message) {
        // Visual Studio repeats everything at the end.
        const bool known = std::any_of(messages.begin(), messages.end(), [&](const auto& other) {
            return other.text == message.text;
        });
        if (!known) {
            messages.push_back(std::move(message));
        }
        return !known;
    };
    const auto addFromCompiler = [&](Place place, const std::string& kind,
                                     const std::string& text) {
        place.file = FindInProject(place.file, project);
        const bool ours = IsInside(place.file, project);
        if (kind == "note" || kind == "message") {
            // A mistake that shows up inside the engine: say which script caused it.
            if (lastIsElsewhere && ours) {
                messages.back().text =
                    Describe(place, project) + ": " + messages.back().text;
                messages.back().file = place.file;
                lastIsElsewhere = false;
            }
            return false;
        }
        const bool isError = kind != "warning";
        if (!isError && !ours) {
            return false;
        }
        const bool added = add({isError ? LogLevel::Error : LogLevel::Warning,
                                ours ? Describe(place, project) + ": " + text : text, place.file});
        lastIsElsewhere = added && !ours;
        return added;
    };

    std::smatch match;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.size() > 4000) {
            continue; // not a message, and regular expressions would struggle
        }
        try {
            if (std::regex_match(line, match, clang)) {
                addFromCompiler({PathFromText(match[1]), match[2]}, match[3], match[4]);
            } else if (std::regex_match(line, match, visualStudio)) {
                // Long messages are cut into lines, all with the same position:
                // "cannot convert", "with", "[", "Member=double", "]".
                const std::string current =
                    match[1].str() + match[2].str() + match[3].str() + match[5].str();
                const std::string text = match[6];
                if (match[3].length() > 0 && current == lastPosition) {
                    if (lastWasAdded && !messages.back().text.ends_with(text)) {
                        messages.back().text += " " + text;
                    }
                    continue;
                }
                lastPosition = current;
                lastWasAdded = addFromCompiler({PathFromText(match[1]), match[2]}, match[4], text);
            } else if (std::regex_match(line, match, position)) {
                addFromCompiler({PathFromText(match[1]), match[2]}, "note", "");
            } else if (std::regex_match(line, match, undefined)) {
                add({LogLevel::Error, match[1].str() + " is used, but its code does not exist.", {}});
            } else if (std::regex_match(line, match, tool)) {
                add({LogLevel::Error, match[2].str() + ": " + match[3].str(), {}});
            } else if (std::regex_match(line, match, cmake)) {
                // The explanation follows, indented, up to an empty line.
                std::string text = match[3];
                for (std::size_t next = i + 1; next < lines.size() && next < i + 8; ++next) {
                    const std::size_t start = lines[next].find_first_not_of(' ');
                    if (start == std::string::npos) {
                        if (text.empty()) {
                            continue;
                        }
                        break;
                    }
                    text += (text.empty() ? "" : " ") + lines[next].substr(start);
                }
                const fs::path file =
                    match[1].matched ? project / PathFromText(match[1]) : fs::path();
                add({LogLevel::Error, "CMake: " + text, file});
            }
        } catch (const std::regex_error&) {
            // Too complicated. The whole text is in last-build.txt.
        }
    }

    // "1 unresolved externals" says nothing new after the message about it.
    if (messages.size() > 1) {
        std::erase_if(messages, [](const BuildMessage& message) {
            return message.text.starts_with("LNK1120:");
        });
    }

    const bool explained = std::any_of(messages.begin(), messages.end(), [](const auto& message) {
        return message.level == LogLevel::Error;
    });
    if (failed && !explained) {
        std::string text = "The build failed. This is the end of what CMake wrote:";
        for (std::size_t i = lines.size() > 15 ? lines.size() - 15 : 0; i < lines.size(); ++i) {
            text += "\n" + lines[i];
        }
        messages.push_back({LogLevel::Error, text, {}});
    }
    return messages;
}

bool HasCode(const fs::path& project) {
    std::error_code ignored;
    return !project.empty() && fs::exists(project / "CMakeLists.txt", ignored);
}

fs::path BuildFolder(const fs::path& project, BuildKind kind) {
    return project / "build" /
           (kind == BuildKind::Exported ? BUILD_SYSTEM_NAME "-export" : BUILD_SYSTEM_NAME);
}

fs::path GameLibraryOf(const fs::path& project) {
    return BuildFolder(project, BuildKind::ForEditor) / "bin" / BUILD_CONFIG /
           ("game" BUILD_LIBRARY_ENDING);
}

fs::path ExportedProgramOf(const fs::path& project) {
    return BuildFolder(project, BuildKind::Exported) / "bin" / kExportConfig /
           ("game" BUILD_PROGRAM_ENDING);
}

bool IsCodeOutdated(const fs::path& project) {
    std::error_code error;
    if (!HasCode(project)) {
        return false;
    }
    const auto built = fs::last_write_time(
        BuiltFile(BuildFolder(project, BuildKind::ForEditor)), error);
    return error || !fs::exists(GameLibraryOf(project), error) || NewestCode(project) > built;
}

bool GameBuild::Start(const fs::path& project, std::string& error, BuildKind kind) {
    Stop();
#if defined(_WIN32)
    // English messages are easier to search for on the internet. The second one
    // stops helpers of Visual Studio from staying in memory.
    _putenv_s("VSLANG", "1033");
    _putenv_s("MSBUILDDISABLENODEREUSE", "1");
#endif
    project_ = project;
    kind_ = kind;
    folder_ = BuildFolder(project, kind);
    output_.clear();
    started_ = std::chrono::steady_clock::now();
    startTime_ = fs::file_time_type::clock::now();
    const fs::path code = CodeFolder(project, folder_, error);
    if (code.empty()) {
        return false;
    }
    std::vector<std::string> command = ConfigureCommand(code, folder_, kind);

    std::error_code ignored;
    const std::string settings = OneText(command) + "\n";
    const std::string before = fs::exists(folder_ / "CMakeCache.txt", ignored)
                                   ? engine::ReadWholeFile(ConfiguredFile(folder_)).value_or("")
                                   : "";
    configured_ = settings + CodeList(project);
    if (before == configured_) {
        configured_.clear();
        running_ = StartCompiling(error);
        return running_;
    }
    fs::remove(ConfiguredFile(folder_), ignored);
    if (!before.starts_with(settings)) {
        // Forgets settings from another place, engine or compiler.
        command.push_back("--fresh");
    }
    running_ = process_.Start(command, error);
    return running_;
}

bool GameBuild::StartCompiling(std::string& error) {
    return process_.Start({CMake(), "--build", PathText(folder_), "--config", ConfigOf(kind_),
                           "--target", "game", "--parallel"},
                          error);
}

float GameBuild::Seconds() const {
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - started_).count();
}

std::optional<BuildResult> GameBuild::Update() {
    if (!running_) {
        return std::nullopt;
    }
    const bool ended = !process_.IsRunning(); // before the last lines are taken
    for (std::string& line : process_.TakeLines()) {
        output_.push_back(std::move(line));
    }
    if (!ended) {
        return std::nullopt;
    }
    bool succeeded = process_.ExitCode() == 0;
    std::string error;
    if (succeeded && !configured_.empty()) {
        engine::WriteWholeFile(ConfiguredFile(folder_), configured_, error);
        configured_.clear();
        if (StartCompiling(error)) {
            return std::nullopt;
        }
        succeeded = false;
        output_.push_back(error);
    }

    running_ = false;
    engine::WriteWholeFile(folder_ / "last-build.txt", OneText(output_), error);
    if (succeeded) {
        // Files that changed during the build count as newer.
        engine::WriteWholeFile(BuiltFile(folder_), "", error);
        std::error_code ignored;
        fs::last_write_time(BuiltFile(folder_), startTime_, ignored);
    }
    return BuildResult{succeeded, Seconds(), ReadBuildOutput(output_, project_, !succeeded)};
}
