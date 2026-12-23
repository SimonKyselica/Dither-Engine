#include "projects.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <string_view>
#include <system_error>
#include <utility>

#include "imgui.h"
#include "ImGuizmo.h"

#include "engine/files.h"
#include "engine/log.h"
#include "engine/path_text.h"
#include "engine/scene_file.h"

#include "project_panel.h"
#include "sounds.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

constexpr double kSecondsBetweenChecks = 0.5;
constexpr std::size_t kMostRecentProjects = 10;

// REGISTER_SCRIPT makes the class known, and the comments say what to do next.
constexpr std::string_view kNewScript = R"(#include "engine/script.h"

using namespace engine;

class NAME : public Script {
public:
    // Variables that are also in the last line appear in the Inspector.
    float speed = 1.0f;

    // Called once, when the game starts.
    void OnStart() override {
    }

    // Called every frame. dt is the time since the last frame, in seconds.
    void OnUpdate(float dt) override {
    }
};

REGISTER_SCRIPT(NAME, speed);
)";

// Not in the project file, because the folder is another one on every computer.
fs::path ExportFolderFile(const Editor& editor) {
    return editor.projectFolder / "build" / "export-folder.txt";
}

fs::path RecoveryFile(const Editor& editor) {
    return editor.projectFolder / "build" / "recovery.txt";
}

void RememberProject(const Editor& editor) {
    if (editor.recentProjectsFile.empty()) {
        return;
    }
    std::string text = PathText(editor.projectFolder) + "\n";
    std::size_t count = 1;
    for (const fs::path& project : RecentProjects(editor)) {
        if (project != editor.projectFolder && count++ < kMostRecentProjects) {
            text += PathText(project) + "\n";
        }
    }
    std::string error;
    if (!WriteWholeFile(editor.recentProjectsFile, text, error)) {
        LogWarning(error);
    }
}

// Reads the project file, if there is one.
void ReadProjectFile(Editor& editor) {
    editor.projectFileText = ReadWholeFile(editor.projectFolder / kProjectFile);
    editor.projectFileBroken = false;
    if (editor.projectFileText) {
        std::string error;
        std::vector<std::string> warnings;
        if (!ProjectFromText(*editor.projectFileText, editor.project, error, warnings)) {
            // It is never overwritten in this state, so that nothing gets lost.
            editor.projectFileBroken = true;
            ShowError(editor, std::string(kProjectFile) + ": " + error);
        }
        for (const std::string& warning : warnings) {
            LogWarning(std::string(kProjectFile) + ": " + warning);
        }
    }
    editor.input.actions = editor.project.input;
    editor.savedProject = ProjectToText(editor.project);
}

void UpdateSettings(Editor& editor) {
    const double now = ImGui::GetTime();
    if (now < editor.nextSettingsCheck || editor.projectFolder.empty() ||
        ImGui::IsAnyItemActive()) {
        return;
    }
    editor.nextSettingsCheck = now + kSecondsBetweenChecks;
    const fs::path file = editor.projectFolder / kProjectFile;
    const std::string text = ProjectToText(editor.project);
    if (ReadWholeFile(file) != editor.projectFileText) {
        // Another program changed it, for example Git.
        ReadProjectFile(editor);
        if (!editor.projectFileBroken) {
            editor.message = std::string("Updated ") + kProjectFile;
        }
    } else if (text != editor.savedProject && !editor.projectFileBroken && editor.saveSettings) {
        std::string error;
        if (WriteWholeFile(file, text, error)) {
            editor.projectFileText = text;
        } else {
            ShowError(editor, error);
        }
        editor.savedProject = text; // do not try again until something changes
    }
}

void ShowMessages(Editor& editor, const std::vector<BuildMessage>& messages) {
    for (const BuildMessage& message : messages) {
        editor.console.AddFromBuild(message.level, message.text, message.file);
        std::fprintf(stderr, "%s\n", message.text.c_str());
    }
}

void UpdateExport(Editor& editor) {
    const auto result = editor.exporting.Update();
    if (!result) {
        return;
    }
    ShowMessages(editor, result->messages);
    if (!result->succeeded) {
        editor.message = "The export failed. The Console says why.";
        editor.panelToFront = "Console";
        return;
    }
    const std::string name = PathText(result->game.filename());
    char seconds[32];
    std::snprintf(seconds, sizeof(seconds), "%.0f", static_cast<double>(result->seconds));
    editor.message = "Exported " + name + " in " + seconds + " seconds";
    Log("The game is ready: " + PathText(result->game));
    if (editor.openFiles) {
        OpenInOwnProgram(result->game.parent_path());
    }
}

void UpdateBuild(Editor& editor) {
    const auto result = editor.build.Update();
    if (!result) {
        return;
    }
    ShowMessages(editor, result->messages);
    const bool play = std::exchange(editor.playAfterBuild, false);
    editor.codeOutdated = !result->succeeded;
    if (!result->succeeded) {
        editor.message = "The build failed. The Console says why.";
        editor.panelToFront = "Console";
        return;
    }
    if (!LoadGame(editor)) {
        editor.panelToFront = "Console";
        return;
    }
    char text[64];
    std::snprintf(text, sizeof(text), "Built in %.1f seconds", static_cast<double>(result->seconds));
    editor.message = text;
    if (play) {
        StartPlaying(editor);
    }
}

} // namespace

fs::path FirstScene(const Editor& editor) {
    if (!editor.project.startScene.empty()) {
        const fs::path file = editor.projectFolder / PathFromText(editor.project.startScene);
        std::error_code ignored;
        if (fs::exists(file, ignored)) {
            return file;
        }
    }
    const auto& scenes = editor.library.Files(FileKind::Scene);
    return scenes.empty() ? fs::path() : editor.library.PathOf(scenes.front());
}

bool IsProject(const fs::path& folder) {
    std::error_code ignored;
    return fs::exists(folder / kProjectFile, ignored);
}

void OpenProject(Editor& editor, const fs::path& folder) {
    StopPlaying(editor);
    editor.build.Stop();
    editor.exporting.Stop();
    editor.playAfterBuild = false;
    editor.module.Unload();
    editor.selectedFile = AssetId::None;
    editor.fileEdit.reset();

    // The path stays the same however the folder was found.
    editor.projectFolder = folder.lexically_normal();
    if (!editor.projectFolder.has_filename()) {
        editor.projectFolder = editor.projectFolder.parent_path(); // it ended with a slash
    }
    StopListening(editor);
    editor.speakers.ForgetAll();
    editor.library.Open(editor.projectFolder);
    editor.world.prefabs = &editor.library;
    editor.gameLibrary = GameLibraryOf(editor.projectFolder);
    editor.nextProjectScan = 0.0;
    editor.project = {};
    editor.project.name = PathText(editor.projectFolder.filename());
    editor.savedProject = ProjectToText(editor.project);
    ReadProjectFile(editor);
    RememberProject(editor);

    NewScene(editor); // something to show if the scene file has a problem
    const fs::path scene = FirstScene(editor);
    const std::string& wanted = editor.project.startScene;
    if (!wanted.empty() && editor.library.NameOf(scene) != Asset(wanted)) {
        LogWarning("The start scene " + wanted + " does not exist.");
    }
    if (!scene.empty()) {
        OpenScene(editor, scene);
    }
    editor.codeOutdated = IsCodeOutdated(editor.projectFolder);
    if (editor.codeOutdated) {
        StartBuild(editor);
    } else if (HasCode(editor.projectFolder)) {
        LoadGame(editor);
    }
    std::error_code ignored;
    if (fs::exists(RecoveryFile(editor), ignored)) {
        editor.dialog = Dialog::Recover;
    }
}

bool MakeProject(Editor& editor, const std::string& name, const fs::path& folder) {
    std::error_code error;
    if (fs::exists(folder, error) && !fs::is_empty(folder, error)) {
        ShowError(editor, PathText(folder) + " already exists and is not empty.");
        return false;
    }
    fs::create_directories(folder, error);
    if (!error) {
        fs::copy(PathFromText(TEMPLATE_FOLDER), folder, fs::copy_options::recursive, error);
    }
    if (error) {
        ShowError(editor, "Cannot make " + PathText(folder) + ": " + error.message());
        return false;
    }
    Project project;
    project.name = name;
    project.startScene = "scenes/start.scene";
    std::string problem;
    if (!WriteWholeFile(folder / kProjectFile, ProjectToText(project), problem)) {
        ShowError(editor, problem);
        return false;
    }
    return true;
}

fs::path FolderForNewProjects(const Editor& editor) {
    // The template is in <engine>/templates/new_project.
    const fs::path engine =
        PathFromText(TEMPLATE_FOLDER).lexically_normal().parent_path().parent_path();
    const fs::path inside = editor.projectFolder.lexically_relative(engine);
    const bool isInside = !inside.empty() && *inside.begin() != "..";
    return (isInside ? engine : editor.projectFolder).parent_path();
}

std::vector<fs::path> RecentProjects(const Editor& editor) {
    std::vector<fs::path> projects;
    const std::string text = ReadWholeFile(editor.recentProjectsFile).value_or("");
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        const fs::path folder = PathFromText(text.substr(start, end - start));
        std::error_code ignored;
        if (!folder.empty() && fs::is_directory(folder, ignored)) {
            projects.push_back(folder);
        }
        start = end + 1;
    }
    return projects;
}

void UpdateProject(Editor& editor) {
    UpdateSettings(editor);
    UpdateBuild(editor);
    UpdateExport(editor);
}

// --- Code -------------------------------------------------------------------

void StartBuild(Editor& editor, bool play) {
    StopPlaying(editor);
    if (!HasCode(editor.projectFolder)) {
        editor.message = "This project has no code yet. Make a script with Create > New script.";
        return;
    }
    editor.console.ClearBuild();
    std::string error;
    if (!editor.build.Start(editor.projectFolder, error)) {
        ShowError(editor, error + ". Is CMake installed?");
        return;
    }
    editor.playAfterBuild = play;
    editor.message.clear();
}

void StartExport(Editor& editor, const fs::path& folder) {
    ExportOrder order{editor.projectFolder, editor.project, folder};
    order.settings.startScene = AssetName(editor.library.NameOf(FirstScene(editor)));
    editor.console.ClearBuild();
    std::string error;
    if (!editor.exporting.Start(std::move(order), error)) {
        ShowError(editor, error);
        return;
    }
    editor.message.clear();
    if (!WriteWholeFile(ExportFolderFile(editor), PathText(folder), error)) {
        LogWarning(error);
    }
}

fs::path FolderForExport(const Editor& editor) {
    const fs::path last = PathFromText(ReadWholeFile(ExportFolderFile(editor)).value_or(""));
    std::error_code ignored;
    return !last.empty() && fs::is_directory(last, ignored)
               ? last
               : editor.projectFolder / "build" / "exported";
}

std::string ScriptNameFrom(const std::string& text) {
    std::string name;
    bool capital = true;
    for (const char letter : text) {
        if (letter == ' ' || letter == '-') {
            capital = true;
            continue;
        }
        name += capital ? static_cast<char>(std::toupper(static_cast<unsigned char>(letter)))
                        : letter;
        capital = false;
    }
    return name;
}

std::string ProblemWithScriptName(const Editor& editor, const std::string& name) {
    if (name.empty()) {
        return "Type a name, such as Door.";
    }
    const bool fits = std::all_of(name.begin(), name.end(), [](char letter) {
        return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') ||
               (letter >= '0' && letter <= '9') || letter == '_';
    });
    if (!fits || (name[0] >= '0' && name[0] <= '9')) {
        return "Use only letters without accents and digits, and begin with a letter.";
    }
    // `using namespace engine` would make these names ambiguous.
    constexpr std::array kTaken = {
        "AssetId", "Camera",  "CameraView", "Entity", "Environment", "Input",   "Light",
        "Log",     "Material", "Matrix4",   "MeshRenderer", "Name",  "Prefab",  "Project",
        "Script",  "Scripts", "Transform",  "Vec2",   "Vec3",        "World"};
    if (std::any_of(kTaken.begin(), kTaken.end(), [&](const char* t) { return name == t; })) {
        return "The engine already has something called " + name + ".";
    }
    std::error_code ignored;
    if (editor.module.FindScript(name) ||
        fs::exists(editor.projectFolder / "scripts" / (name + ".cpp"), ignored)) {
        return "There already is a script called " + name + ".";
    }
    return {};
}

void MakeScript(Editor& editor, const std::string& name) {
    std::string text(kNewScript);
    constexpr std::string_view kPlaceholder = "NAME";
    for (std::size_t at = text.find(kPlaceholder); at != std::string::npos;
         at = text.find(kPlaceholder, at + name.size())) {
        text.replace(at, kPlaceholder.size(), name);
    }
    std::string error;
    const fs::path file = editor.projectFolder / "scripts" / (name + ".cpp");
    if (!WriteWholeFile(file, text, error)) {
        ShowError(editor, error);
        return;
    }
    if (!HasCode(editor.projectFolder)) {
        std::error_code problem;
        fs::copy_file(PathFromText(TEMPLATE_FOLDER) / "CMakeLists.txt",
                      editor.projectFolder / "CMakeLists.txt", problem);
        if (problem) {
            ShowError(editor, "Cannot write CMakeLists.txt: " + problem.message());
            return;
        }
    }
    editor.nextProjectScan = 0.0;
    if (editor.world.IsValid(editor.selected) && !editor.playing) {
        auto* scripts = editor.world.TryGet<Scripts>(editor.selected);
        scripts = scripts ? scripts : &editor.world.Add<Scripts>(editor.selected);
        scripts->list.push_back({name, {}});
        editor.edited = true;
    }
    StartBuild(editor);
    if (editor.openFiles) {
        OpenInOwnProgram(file);
    }
}

void OpenScriptFile(Editor& editor, const std::string& script) {
    const ScriptType* type = editor.module.FindScript(script);
    const fs::path file = type ? PathFromText(type->file)
                               : editor.projectFolder / "scripts" / PathFromText(script + ".cpp");
    std::error_code ignored;
    if (fs::exists(file, ignored)) {
        OpenInOwnProgram(file);
    } else {
        ShowError(editor, "There is no file " + PathText(file));
    }
}

// --- Recovery ---------------------------------------------------------------

void KeepRecoveryCopy(const Editor& editor) {
    if (editor.history.IsSaved()) {
        return; // the scene file is just as good
    }
    // The first line says which scene it is.
    const std::string scene = AssetName(editor.library.NameOf(editor.sceneFile));
    std::string error;
    if (!WriteWholeFile(RecoveryFile(editor), scene + "\n" + editor.sceneBeforePlay, error)) {
        LogWarning(error);
    }
}

void RemoveRecoveryCopy(const Editor& editor) {
    std::error_code ignored;
    fs::remove(RecoveryFile(editor), ignored); // made by KeepRecoveryCopy
}

void Recover(Editor& editor) {
    const std::string text = ReadWholeFile(RecoveryFile(editor)).value_or("");
    const std::size_t lineEnd = std::min(text.find('\n'), text.size());
    const std::string scene = text.substr(0, lineEnd);
    if (scene.empty()) {
        NewScene(editor);
    } else if (!OpenScene(editor, editor.projectFolder / PathFromText(scene))) {
        return;
    }
    const SceneLoadResult result =
        SceneFromText(std::string_view(text).substr(std::min(lineEnd + 1, text.size())),
                      editor.world);
    if (!result.Ok()) {
        ShowError(editor, result.error);
        return;
    }
    // One step to undo, and the scene counts as changed.
    editor.history.Commit(editor.world, editor.selected);
    RemoveRecoveryCopy(editor);
    editor.message = "The changes are back. Save the scene to keep them.";
}
