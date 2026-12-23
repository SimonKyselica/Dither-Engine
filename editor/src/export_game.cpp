#include "export_game.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <system_error>
#include <utility>

#include "engine/files.h"
#include "engine/image.h"
#include "engine/path_text.h"

#include "icon_files.h"

namespace fs = std::filesystem;

using engine::PathFromText;
using engine::PathText;

namespace {

constexpr const char* kPackName = "game.data"; // the runtime looks for this name

// The game is put together here first. This way a failure never leaves half a game in
// the folder of the user.
fs::path Workshop(const fs::path& project) {
    return BuildFolder(project, BuildKind::Exported) / "finished";
}

bool Copy(const fs::path& from, const fs::path& to, std::string& error) {
    std::error_code problem;
    fs::create_directories(to.parent_path(), problem);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, problem);
    if (problem) {
        error = "Cannot copy " + PathText(from.filename()) + " to " +
                PathText(to.parent_path()) + ": " + problem.message();
    }
    return !problem;
}

std::optional<engine::ImageData> ReadIcon(const ExportOrder& order, std::string& error) {
    const std::string& name = engine::AssetName(order.settings.window.icon);
    const auto bytes = engine::ReadWholeFile(order.project / PathFromText(name));
    if (!bytes) {
        error = "The icon " + name + " does not exist.";
        return std::nullopt;
    }
    auto picture = engine::DecodeImage(*bytes, error);
    if (!picture) {
        error = name + ": " + error;
    }
    return picture;
}

bool WritePackOf(const ExportOrder& order, const fs::path& pack, std::string& error) {
    const fs::path projectFile = Workshop(order.project) / engine::kProjectFile;
    if (!engine::WriteWholeFile(projectFile, engine::ProjectToText(order.settings), error)) {
        return false;
    }
    std::vector<engine::PackedFile> files = AssetsOf(order.project);
    files.push_back({engine::kProjectFile, projectFile});
    return engine::WritePack(pack, files, error);
}

#if defined(__APPLE__)

std::string ForXml(const std::string& text) {
    std::string result;
    for (const char letter : text) {
        switch (letter) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        default: result += letter;
        }
    }
    return result;
}

// macOS tells apps apart by a text like "game.dither.my-game".
std::string BundleId(const std::string& name) {
    std::string id;
    for (const char letter : name) {
        const auto code = static_cast<unsigned char>(letter);
        if (code < 128 && std::isalnum(code)) {
            id += static_cast<char>(std::tolower(code));
        } else if (code >= 128) {
            id += std::to_string(code); // so that "Ž" and "Š" are not the same game
        } else if (!id.empty() && id.back() != '-') {
            id += '-';
        }
    }
    return "game.dither." + (id.empty() ? "game" : id);
}

std::string InfoPlist(const ExportOrder& order) {
    std::string text = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
)";
    const auto add = [&text](const char* key, const std::string& value) {
        text += std::string("    <key>") + key + "</key>\n    <string>" + ForXml(value) +
                "</string>\n";
    };
    add("CFBundleExecutable", "game");
    add("CFBundleIdentifier", BundleId(order.settings.name));
    add("CFBundleName", order.settings.name);
    add("CFBundleDisplayName", order.settings.name);
    add("CFBundlePackageType", "APPL");
    add("CFBundleShortVersionString", "1.0");
    add("CFBundleVersion", "1");
    add("LSMinimumSystemVersion", kOldestMacOS);
    add("LSApplicationCategoryType", "public.app-category.games");
    if (order.settings.window.icon != engine::AssetId::None) {
        add("CFBundleIconFile", "icon.icns");
    }
    return text + "    <key>NSHighResolutionCapable</key>\n    <true/>\n</dict>\n</plist>\n";
}

#endif

} // namespace

const char* ProblemWithName(const std::string& name) {
    if (name.empty() || name.find_first_not_of(' ') == std::string::npos) {
        return "Type a name.";
    }
    if (name.find_first_of("/\\:*?\"<>|") != std::string::npos ||
        std::any_of(name.begin(), name.end(),
                    [](char c) { return static_cast<unsigned char>(c) < 32; })) {
        return "A name cannot contain / \\ : * ? \" < > |";
    }
    if (name.front() == ' ' || name.front() == '.' || name.back() == ' ' || name.back() == '.') {
        return "A name cannot start or end with a space or a dot.";
    }
    return nullptr;
}

fs::path ExportedGame(const fs::path& folder, const std::string& name) {
#if defined(__APPLE__)
    return folder / PathFromText(name + ".app");
#else
    return folder / PathFromText(name);
#endif
}

bool IsInTheWay(const fs::path& game) {
#if defined(__APPLE__)
    const fs::path pack = game / "Contents" / "Resources" / kPackName;
#else
    const fs::path pack = game / kPackName;
#endif
    std::error_code ignored;
    return fs::exists(game, ignored) && !fs::exists(pack, ignored) &&
           !(fs::is_directory(game, ignored) && fs::is_empty(game, ignored));
}

std::vector<engine::PackedFile> AssetsOf(const fs::path& project) {
    std::vector<engine::PackedFile> files;
    std::error_code error;
    fs::recursive_directory_iterator entry(
        project, fs::directory_options::skip_permission_denied, error);
    for (const fs::recursive_directory_iterator end; !error && entry != end;
         entry.increment(error)) {
        const std::string name = PathText(entry->path().filename());
        std::error_code ignored;
        if (name.starts_with('.') || (entry.depth() == 0 && name == "build")) {
            if (entry->is_directory(ignored)) {
                entry.disable_recursion_pending();
            }
            continue;
        }
        // Some models are in several files, and .import has their settings.
        const bool isPart = name.ends_with(".import") || name.ends_with(".bin") ||
                            name.ends_with(".mtl");
        if ((isPart || engine::KindOfFile(name) != engine::FileKind::Other) &&
            entry->is_regular_file(ignored)) {
            files.push_back({engine::GenericPathText(entry->path().lexically_relative(project)),
                             entry->path()});
        }
    }
    std::sort(files.begin(), files.end(),
              [](const auto& a, const auto& b) { return a.name < b.name; });
    return files;
}

bool GameExport::Start(ExportOrder order, std::string& error) {
    Stop();
    order_ = std::move(order);
    result_ = {};
    result_.game = ExportedGame(order_.folder, order_.settings.name);
    if (const char* problem = ProblemWithName(order_.settings.name)) {
        error = problem;
        return false;
    }
    if (IsInTheWay(result_.game)) {
        error = "There already is something else called " + PathText(result_.game.filename()) +
                " in this folder.";
        return false;
    }
    if (order_.settings.window.icon != engine::AssetId::None && !ReadIcon(order_, error)) {
        return false;
    }
#if defined(_WIN32)
    // The icon is a part of the program. GLFW, which raylib uses for its window, also
    // looks for this name.
    const fs::path folder = BuildFolder(order_.project, BuildKind::Exported);
    std::string resources = "// Written by the editor.\n";
    if (order_.settings.window.icon != engine::AssetId::None) {
        const std::string icon = WindowsIcon(*ReadIcon(order_, error));
        if (!engine::WriteWholeFile(folder / "icon.ico", icon, error)) {
            return false;
        }
        // The number changes with the icon, so that the compiler reads it again.
        resources += "// " + std::to_string(std::hash<std::string>()(icon)) +
                     "\nGLFW_ICON ICON \"icon.ico\"\n";
    }
    if (engine::ReadWholeFile(folder / "game.rc") != resources &&
        !engine::WriteWholeFile(folder / "game.rc", resources, error)) {
        return false;
    }
#endif
    if (!build_.Start(order_.project, error, BuildKind::Exported)) {
        return false;
    }
    step_ = Step::Build;
    return true;
}

void GameExport::Stop() {
    build_.Stop();
    signing_.Stop();
    step_ = Step::None;
}

std::optional<ExportResult> GameExport::Update() {
    std::string error;
    if (step_ == Step::Build) {
        auto built = build_.Update();
        if (!built) {
            return std::nullopt;
        }
        result_.messages = std::move(built->messages);
        if (!built->succeeded) {
            step_ = Step::None;
            result_.seconds = Seconds();
            return result_;
        }
        if (!PutTogether(error)) {
            return Finish(error);
        }
#if defined(__APPLE__)
        // Without a certificate from Apple, "-" still protects the app against damage.
        // Macs with Apple chips do not open an app without any signature.
        if (!signing_.Start({"/usr/bin/codesign", "--force", "--sign", "-",
                             PathText(Workshop(order_.project) / result_.game.filename())},
                            error)) {
            return Finish(error);
        }
        step_ = Step::Sign;
        return std::nullopt;
#else
        MoveIntoPlace(error);
        return Finish(error);
#endif
    }
    if (step_ == Step::Sign && !signing_.IsRunning()) {
        if (signing_.ExitCode() == 0) {
            MoveIntoPlace(error);
        } else {
            error = "macOS cannot sign the app:";
            for (const std::string& line : signing_.TakeLines()) {
                error += "\n" + line;
            }
        }
        return Finish(error);
    }
    return std::nullopt;
}

ExportResult GameExport::Finish(const std::string& error) {
    step_ = Step::None;
    if (!error.empty()) {
        result_.messages.push_back({engine::LogLevel::Error, error, {}});
    }
    result_.succeeded = error.empty();
    result_.seconds = Seconds();
    return result_;
}

bool GameExport::PutTogether(std::string& error) {
    std::error_code ignored;
    const fs::path workshop = Workshop(order_.project);
    fs::remove_all(workshop, ignored); // only this class puts something there
    const fs::path game = workshop / result_.game.filename();
    const fs::path licenses =
        BuildFolder(order_.project, BuildKind::Exported) / "licenses.txt";
#if defined(__APPLE__)
    const fs::path contents = game / "Contents";
    const fs::path resources = contents / "Resources";
    if (!Copy(ExportedProgramOf(order_.project), contents / "MacOS" / "game", error) ||
        !Copy(licenses, resources / "licenses.txt", error) ||
        !engine::WriteWholeFile(contents / "Info.plist", InfoPlist(order_), error)) {
        return false;
    }
    if (order_.settings.window.icon != engine::AssetId::None) {
        const auto picture = ReadIcon(order_, error);
        if (!picture ||
            !engine::WriteWholeFile(resources / "icon.icns", MacIcon(*picture), error)) {
            return false;
        }
    }
    return WritePackOf(order_, resources / kPackName, error);
#else
    return Copy(ExportedProgramOf(order_.project),
                game / PathFromText(order_.settings.name + BUILD_PROGRAM_ENDING), error) &&
           Copy(licenses, game / "licenses.txt", error) &&
           WritePackOf(order_, game / kPackName, error);
#endif
}

bool GameExport::MoveIntoPlace(std::string& error) {
    const fs::path from = Workshop(order_.project) / result_.game.filename();
    const fs::path& to = result_.game;
    std::error_code problem;
    fs::create_directories(order_.folder, problem); // copying reports the problem
    if (IsInTheWay(to)) {
        error = "There already is something else called " + PathText(to.filename()) +
                " in this folder.";
        return false;
    }
#if defined(__APPLE__)
    // Copy it beside the old one first, and swap them when nothing can fail any more.
    // The folder can be on another disk, so moving is not always possible.
    fs::path arriving = to;
    arriving.replace_filename("." + PathText(to.filename()) + ".new");
    fs::remove_all(arriving, problem); // left over if the computer crashed
    fs::copy(from, arriving, fs::copy_options::recursive, problem);
    if (!problem) {
        fs::remove_all(to, problem);
    }
    if (!problem) {
        fs::rename(arriving, to, problem);
    }
    if (problem) {
        error = "Cannot write " + PathText(to) + ": " + problem.message();
        std::error_code ignored;
        fs::remove_all(arriving, ignored);
        return false;
    }
    return true;
#else
    // Other files in this folder may belong to the user, so it is never emptied.
    for (const fs::directory_entry& file : fs::directory_iterator(from, problem)) {
        if (!Copy(file.path(), to / file.path().filename(), error)) {
            error += "\nIs the game still open?";
            return false;
        }
    }
    return true;
#endif
}
