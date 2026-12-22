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
// are built with the same tools and in the same way.

// Each system has a folder of its own, so one project folder can be shared.
fs::path BuildFolder(const fs::path& project) {
    return project / "build" / BUILD_SYSTEM_NAME;
}

// These two are empty or short files that only the editor reads.
fs::path ConfiguredFile(const fs::path& project) {
    return BuildFolder(project) / "configured.txt"; // what CMake knows about the project
}
fs::path BuiltFile(const fs::path& project) {
    return BuildFolder(project) / ("built-" BUILD_CONFIG ".txt"); // its time is what matters
}

std::string CMake() {
    // A newer version may have been installed somewhere else since then.
    std::error_code ignored;
    return fs::exists(PathFromText(BUILD_CMAKE), ignored) ? BUILD_CMAKE : "cmake";
}

std::vector<std::string> ConfigureCommand(const fs::path& project) {
    std::vector<std::string> command = {
        CMake(), "-S", PathText(project), "-B", PathText(BuildFolder(project)),
        "-G", BUILD_GENERATOR, "-DDitherEngine_DIR=" BUILD_ENGINE_PACKAGE};
    const auto add = [&command](const std::string& option, const std::string& value) {
        if (!value.empty()) {
            command.push_back(option + value);
        }
    };
    add("-DCMAKE_BUILD_TYPE=", BUILD_TYPE);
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

fs::path GameLibraryOf(const fs::path& project) {
    return BuildFolder(project) / "bin" / BUILD_CONFIG / ("game" BUILD_LIBRARY_ENDING);
}

bool IsCodeOutdated(const fs::path& project) {
    std::error_code error;
    if (!HasCode(project)) {
        return false;
    }
    const auto built = fs::last_write_time(BuiltFile(project), error);
    return error || !fs::exists(GameLibraryOf(project), error) || NewestCode(project) > built;
}

bool GameBuild::Start(const fs::path& project, std::string& error) {
    Stop();
#if defined(_WIN32)
    // English messages are easier to search for on the internet. The second one
    // stops helpers of Visual Studio from staying in memory.
    _putenv_s("VSLANG", "1033");
    _putenv_s("MSBUILDDISABLENODEREUSE", "1");
#endif
    project_ = project;
    output_.clear();
    started_ = std::chrono::steady_clock::now();
    startTime_ = fs::file_time_type::clock::now();
    std::vector<std::string> command = ConfigureCommand(project);

    std::error_code ignored;
    const std::string settings = OneText(command) + "\n";
    const std::string before = fs::exists(BuildFolder(project) / "CMakeCache.txt", ignored)
                                   ? engine::ReadWholeFile(ConfiguredFile(project)).value_or("")
                                   : "";
    configured_ = settings + CodeList(project);
    if (before == configured_) {
        configured_.clear();
        running_ = StartCompiling(error);
        return running_;
    }
    fs::remove(ConfiguredFile(project), ignored);
    if (!before.starts_with(settings)) {
        // Forgets settings from another place, engine or compiler.
        command.push_back("--fresh");
    }
    running_ = process_.Start(command, error);
    return running_;
}

bool GameBuild::StartCompiling(std::string& error) {
    return process_.Start({CMake(), "--build", PathText(BuildFolder(project_)), "--config",
                           BUILD_CONFIG, "--target", "game", "--parallel"},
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
        engine::WriteWholeFile(ConfiguredFile(project_), configured_, error);
        configured_.clear();
        if (StartCompiling(error)) {
            return std::nullopt;
        }
        succeeded = false;
        output_.push_back(error);
    }

    running_ = false;
    engine::WriteWholeFile(BuildFolder(project_) / "last-build.txt", OneText(output_), error);
    if (succeeded) {
        // Files that changed during the build count as newer.
        engine::WriteWholeFile(BuiltFile(project_), "", error);
        std::error_code ignored;
        fs::last_write_time(BuiltFile(project_), startTime_, ignored);
    }
    return BuildResult{succeeded, Seconds(), ReadBuildOutput(output_, project_, !succeeded)};
}
