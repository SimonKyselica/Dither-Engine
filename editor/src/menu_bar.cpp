#include "menu_bar.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <system_error>
#include <utility>

#include "imgui.h"
#include "imgui_internal.h" // GetKeyChordName
#include "imgui_stdlib.h"

#include "engine/path_text.h"

#include "assets.h"
#include "objects.h"
#include "project_panel.h"
#include "projects.h"

namespace fs = std::filesystem;

using engine::AssetId;

namespace {

// ImGui turns Ctrl into Cmd on a Mac.
constexpr ImGuiKeyChord kNew = ImGuiMod_Ctrl | ImGuiKey_N;
constexpr ImGuiKeyChord kSave = ImGuiMod_Ctrl | ImGuiKey_S;
constexpr ImGuiKeyChord kSaveAs = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S;
constexpr ImGuiKeyChord kUndo = ImGuiMod_Ctrl | ImGuiKey_Z;
constexpr ImGuiKeyChord kRedo = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z;
constexpr ImGuiKeyChord kRedoWindows = ImGuiMod_Ctrl | ImGuiKey_Y;
constexpr ImGuiKeyChord kDuplicate = ImGuiMod_Ctrl | ImGuiKey_D;
constexpr ImGuiKeyChord kPlay = ImGuiMod_Ctrl | ImGuiKey_P;
constexpr ImGuiKeyChord kBuild = ImGuiMod_Ctrl | ImGuiKey_B;

struct Commands {
    bool newScene, save, saveAs, undo, redo, duplicate, togglePlay, build;
};

Commands ReadShortcuts(const Editor& editor) {
    if (editor.dialog != Dialog::None || editor.camera.IsFlying()) {
        return {};
    }
    // A text field that is being edited keeps shortcuts it uses itself, such as
    // undo. Repeat means: again and again while the keys are held.
    const auto pressed = [](ImGuiKeyChord keys, ImGuiInputFlags flags = 0) {
        return ImGui::Shortcut(keys, ImGuiInputFlags_RouteGlobal | flags);
    };
    if (editor.gameInput.HasKeyboard()) {
        // Ctrl and D could mean "crouch and go right" in the game.
        Commands commands{};
        commands.togglePlay = pressed(kPlay);
        return commands;
    }
    return {
        .newScene = pressed(kNew),
        .save = pressed(kSave),
        .saveAs = pressed(kSaveAs),
        .undo = pressed(kUndo, ImGuiInputFlags_Repeat),
        .redo = pressed(kRedo, ImGuiInputFlags_Repeat) ||
                pressed(kRedoWindows, ImGuiInputFlags_Repeat),
        .duplicate = pressed(kDuplicate),
        .togglePlay = pressed(kPlay),
        .build = pressed(kBuild),
    };
}

void AddMenuItem(const char* label, ImGuiKeyChord keys, bool& clicked, bool enabled = true) {
    // The name of a key is only valid until the next call, so copy it.
    const std::string shortcut = ImGui::GetKeyChordName(keys);
    clicked |= ImGui::MenuItem(label, shortcut.c_str(), false, enabled);
}

void DrawSceneList(Editor& editor, const std::vector<ProjectFile>& files) {
    for (const ProjectFile& file : files) {
        // Two folders may contain scenes with the same name.
        ImGui::PushID(&file);
        DrawSceneList(editor, file.children);
        if (IsScene(file.path) &&
            ImGui::MenuItem(engine::PathText(file.path.filename()).c_str(), nullptr,
                            file.path == editor.sceneFile)) {
            AskToSaveBefore(editor, [path = file.path](Editor& e) { OpenScene(e, path); });
        }
        ImGui::PopID();
    }
}

void DrawMenus(Editor& editor, Commands& commands) {
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New project...")) {
            editor.dialog = Dialog::NewProject;
        }
        if (ImGui::MenuItem("Open project...")) {
            editor.dialog = Dialog::OpenProject;
        }
        ImGui::Separator();
        AddMenuItem("New scene", kNew, commands.newScene);
        if (ImGui::BeginMenu("Open scene")) {
            DrawSceneList(editor, editor.projectFiles);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        AddMenuItem("Save scene", kSave, commands.save, !editor.playing);
        AddMenuItem("Save scene as...", kSaveAs, commands.saveAs, !editor.playing);
        if (ImGui::MenuItem("Go back to the saved scene", nullptr, false,
                            !editor.sceneFile.empty())) {
            RevertToSavedScene(editor);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Export game...", nullptr, false, !editor.exporting.IsRunning())) {
            editor.dialog = Dialog::Export;
        }
        ImGui::SetItemTooltip("Makes a game that runs without the editor");
        ImGui::Separator();
        if (ImGui::MenuItem("Quit")) {
            AskToSaveBefore(editor, [](Editor& e) { e.quit = true; });
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        const bool hasSelection = editor.world.IsValid(editor.selected);
        AddMenuItem("Undo", kUndo, commands.undo, !editor.playing && editor.history.CanUndo());
        AddMenuItem("Redo", kRedo, commands.redo, !editor.playing && editor.history.CanRedo());
        ImGui::Separator();
        AddMenuItem("Duplicate", kDuplicate, commands.duplicate, hasSelection);
        if (ImGui::MenuItem("Delete", "Delete", false, hasSelection)) {
            DeleteSelected(editor);
        }
        if (ImGui::MenuItem("Look at selected", "F", false, hasSelection)) {
            LookAtSelected(editor);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Create")) {
        DrawCreateMenu(editor, engine::kNoEntity);
        ImGui::Separator();
        if (ImGui::MenuItem("New script...")) {
            editor.dialog = Dialog::NewScript;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Game")) {
        AddMenuItem(editor.playing ? "Stop playing" : "Start playing", kPlay,
                    commands.togglePlay);
        AddMenuItem("Build", kBuild, commands.build, !editor.build.IsRunning());
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        ImGui::MenuItem("Show all colliders", nullptr, &editor.showColliders);
        ImGui::SetItemTooltip("Draws green lines around everything that is solid.");
        if (ImGui::MenuItem("Put all panels back")) {
            editor.resetLayout = true;
        }
        ImGui::EndMenu();
    }
}

void DrawBuildButton(Editor& editor, Commands& commands) {
    if (editor.build.IsRunning()) {
        // ### keeps the item the same while its text changes.
        char label[64];
        std::snprintf(label, sizeof(label), "Building... %.0f s###Build",
                      static_cast<double>(editor.build.Seconds()));
        ImGui::MenuItem(label, nullptr, false, false);
        return;
    }
    if (editor.codeOutdated) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.9f, 0.5f, 1.0f));
    }
    commands.build |= ImGui::MenuItem("Build###Build", nullptr, false, HasCode(editor.projectFolder));
    if (editor.codeOutdated) {
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("The code has changed. Build it to use the new version.");
    } else {
        ImGui::SetItemTooltip("Turns your scripts into a program");
    }
}

void DrawPlayButton(Editor& editor, Commands& commands) {
    ImGui::Separator();
    if (editor.playing) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.2f, 1.0f));
    }
    commands.togglePlay |= ImGui::MenuItem(editor.playing ? "Stop" : "Play");
    if (editor.playing) {
        ImGui::PopStyleColor();
    }
    DrawBuildButton(editor, commands);
    if (editor.exporting.IsRunning()) {
        char label[64];
        std::snprintf(label, sizeof(label), "Exporting... %.0f s###Exporting",
                      static_cast<double>(editor.exporting.Seconds()));
        ImGui::MenuItem(label, nullptr, false, false);
    }
    // Someone built the code outside the editor, for example in Visual Studio.
    if (!editor.build.IsRunning() && editor.module.HasNewBuild()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.9f, 0.5f, 1.0f));
        if (ImGui::MenuItem("Load new build")) {
            LoadGame(editor);
        }
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("Your game code was built again. Click to use it.");
    }
    ImGui::Separator();
    ImGui::TextDisabled("%s", editor.playing ? "Playing. Changes are undone when you press Stop."
                                             : editor.message.c_str());
}

// --- Dialogs ----------------------------------------------------------------

void CloseDialog(Editor& editor) {
    editor.dialog = Dialog::None;
    editor.afterSaving = nullptr;
    ImGui::CloseCurrentPopup();
}

// Continues with what the user wanted before the question came up.
void FinishDialog(Editor& editor) {
    const auto action = std::exchange(editor.afterSaving, nullptr);
    CloseDialog(editor);
    if (action) {
        action(editor);
    }
}

void DrawUnsavedChanges(Editor& editor) {
    const std::string name = editor.sceneFile.empty()
                                 ? "the new scene"
                                 : engine::PathText(editor.sceneFile.filename());
    ImGui::Text("Save the changes to %s?", name.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Save")) {
        if (editor.sceneFile.empty()) {
            editor.dialog = Dialog::SaveAs; // asks for a name, then continues
            ImGui::CloseCurrentPopup();
        } else if (SaveScene(editor)) {
            FinishDialog(editor);
        } else {
            CloseDialog(editor); // the menu bar says what went wrong
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't save")) {
        FinishDialog(editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    }
}

void DrawSaveAs(Editor& editor) {
    ImGui::TextUnformatted("Name of the scene:");
    if (ImGui::IsWindowAppearing()) {
        editor.nameToSave = editor.sceneFile.empty()
                                ? "New scene"
                                : engine::PathText(editor.sceneFile.stem());
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(320.0f);
    const bool enter = ImGui::InputText("##scene name", &editor.nameToSave,
                                        ImGuiInputTextFlags_EnterReturnsTrue |
                                            ImGuiInputTextFlags_AutoSelectAll);

    const char* problem = ProblemWithName(editor.nameToSave);
    fs::path file;
    bool replaces = false;
    if (!problem) {
        file = editor.projectFolder / "scenes" /
               engine::PathFromText(editor.nameToSave + ".scene");
        std::error_code ignored;
        replaces = file != editor.sceneFile && fs::exists(file, ignored);
    }
    ImGui::TextDisabled("%s", problem ? problem
                              : replaces ? "A scene with this name exists. Saving replaces it."
                                         : "It goes into the project's scenes folder.");

    ImGui::BeginDisabled(problem != nullptr);
    const bool save = ImGui::Button(replaces ? "Replace" : "Save");
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel");
    // Enter alone must not replace another scene.
    if (!problem && (save || (enter && !replaces))) {
        if (SaveSceneAs(editor, file)) {
            FinishDialog(editor);
        } else {
            CloseDialog(editor);
        }
    } else if (cancel) {
        CloseDialog(editor);
    }
}

void DrawReplaceFiles(Editor& editor) {
    ImGui::TextUnformatted("The project already has different files with these names:");
    for (const FileToCopy& copy : editor.filesToCopy) {
        std::error_code ignored;
        if (fs::exists(copy.to, ignored)) {
            ImGui::BulletText("%s", engine::PathText(copy.to.filename()).c_str());
        }
    }
    ImGui::TextUnformatted("Replacing them cannot be undone.");
    ImGui::Spacing();
    if (ImGui::Button("Replace")) {
        CloseDialog(editor);
        CopyFiles(editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    }
}

// --- Projects and scripts

// A path that can be typed, or chosen in the dialog of the system.
bool DrawFolderInput(Editor& editor, const char* question) {
    const float button = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SetNextItemWidth(460.0f - button - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputText("##folder", &editor.folderText,
                                        ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) {
        editor.folderDialog.Open(question);
    }
    if (const auto folder = editor.folderDialog.TakeResult()) {
        editor.folderText = engine::PathText(*folder);
    }
    return enter;
}

void DrawNewProject(Editor& editor) {
    if (ImGui::IsWindowAppearing()) {
        editor.newName = "My game";
        editor.folderText = engine::PathText(FolderForNewProjects(editor));
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::TextUnformatted("Name of the game:");
    ImGui::SetNextItemWidth(460.0f);
    ImGui::InputText("##project name", &editor.newName, ImGuiInputTextFlags_AutoSelectAll);
    ImGui::TextUnformatted("Make its folder in:");
    DrawFolderInput(editor, "Where should the new project go?");

    const char* problem = ProblemWithName(editor.newName);
    const fs::path parent = engine::PathFromText(editor.folderText);
    fs::path folder;
    std::error_code ignored;
    if (!problem) {
        folder = parent / engine::PathFromText(editor.newName);
        problem = !parent.is_absolute()               ? "Type the whole path of the folder."
                  : !fs::is_directory(parent, ignored) ? "This folder does not exist."
                  : fs::exists(folder, ignored)        ? "There already is a folder with this name."
                                                       : nullptr;
    }
    ImGui::TextDisabled("%s", problem ? problem : engine::PathText(folder).c_str());
    ImGui::BeginDisabled(problem != nullptr);
    const bool make = ImGui::Button("Make project");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    } else if (make) {
        CloseDialog(editor);
        if (MakeProject(editor, editor.newName, folder)) {
            AskToSaveBefore(editor, [folder](Editor& e) { OpenProject(e, folder); });
        }
    }
}

void DrawOpenProject(Editor& editor) {
    if (ImGui::IsWindowAppearing()) {
        editor.folderText.clear();
    }
    fs::path chosen;
    ImGui::TextUnformatted("Opened before:");
    for (const fs::path& project : RecentProjects(editor)) {
        const std::string label = engine::PathText(project.filename()) + "##" +
                                  engine::PathText(project);
        if (ImGui::Selectable(label.c_str(), project == editor.projectFolder,
                              ImGuiSelectableFlags_NoAutoClosePopups)) {
            chosen = project;
        }
        ImGui::SetItemTooltip("%s", engine::PathText(project).c_str());
    }
    ImGui::Spacing();
    ImGui::TextUnformatted("Or another folder:");
    const bool enter = DrawFolderInput(editor, "Which project do you want to open?");
    const fs::path folder = engine::PathFromText(editor.folderText);
    std::error_code ignored;
    const char* problem =
        editor.folderText.empty()            ? ""
        : !fs::is_directory(folder, ignored) ? "This folder does not exist."
        : !IsProject(folder) ? "This folder has no project.json. Opening it makes it a project."
                             : "";
    ImGui::TextDisabled("%s", problem);
    ImGui::BeginDisabled(!fs::is_directory(folder, ignored));
    if (ImGui::Button("Open") || (enter && IsProject(folder))) {
        chosen = folder;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    } else if (!chosen.empty()) {
        CloseDialog(editor);
        AskToSaveBefore(editor, [chosen](Editor& e) { OpenProject(e, chosen); });
    }
}

void DrawNewScript(Editor& editor) {
    if (ImGui::IsWindowAppearing()) {
        editor.newName.clear();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::TextUnformatted("What is the script called?");
    ImGui::SetNextItemWidth(360.0f);
    const bool enter =
        ImGui::InputText("##script name", &editor.newName, ImGuiInputTextFlags_EnterReturnsTrue);
    const std::string name = ScriptNameFrom(editor.newName);
    const std::string problem = ProblemWithScriptName(editor, name);
    ImGui::TextDisabled("%s", problem.empty() ? ("Makes scripts/" + name + ".cpp").c_str()
                                              : problem.c_str());
    if (editor.world.IsValid(editor.selected)) {
        ImGui::TextDisabled("It is added to %s.",
                            editor.world.Get<engine::Name>(editor.selected).value.c_str());
    }
    ImGui::BeginDisabled(!problem.empty());
    const bool make = ImGui::Button("Make script");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    } else if (problem.empty() && (make || enter)) {
        CloseDialog(editor);
        MakeScript(editor, name);
    }
}

// A drop-down list with files of the project. Returns true when another one is chosen.
bool DrawFileList(const char* label, AssetId& chosen, const std::vector<AssetId>& files,
                  const char* nothing) {
    const char* shown = chosen == AssetId::None ? nothing : engine::AssetName(chosen).c_str();
    bool changed = false;
    if (ImGui::BeginCombo(label, shown)) {
        const auto option = [&](AssetId file, const char* name) {
            if (ImGui::Selectable(name, file == chosen)) {
                changed = file != chosen;
                chosen = file;
            }
        };
        if (nothing) {
            option(AssetId::None, nothing);
        }
        for (const AssetId file : files) {
            option(file, engine::AssetName(file).c_str());
        }
        ImGui::EndCombo();
    }
    return changed;
}

void DrawExport(Editor& editor) {
    engine::Project& project = editor.project;
    if (ImGui::IsWindowAppearing()) {
        editor.folderText = engine::PathText(FolderForExport(editor));
    }
    const float width = 460.0f;
    const float labels = 110.0f;
    const auto row = [labels, width](const char* label) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(labels);
        ImGui::SetNextItemWidth(width - labels);
    };
    row("Name");
    ImGui::InputText("##game name", &project.name);
    row("First scene");
    AssetId scene = editor.library.NameOf(FirstScene(editor));
    if (DrawFileList("##first scene", scene, editor.library.Files(engine::FileKind::Scene),
                     nullptr)) {
        project.startScene = engine::AssetName(scene);
    }
    row("Icon");
    DrawFileList("##icon", project.window.icon, editor.library.Files(engine::FileKind::Picture),
                 "(the usual one of the system)");
    row("Window");
    int size[] = {project.window.width, project.window.height};
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::InputInt2("##window size", size)) {
        project.window.width = std::clamp(size[0], 320, 16384);
        project.window.height = std::clamp(size[1], 240, 16384);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Start in full screen", &project.window.fullscreen);
    ImGui::SetItemTooltip("Players can change it with Alt+Enter (Option+Enter on a Mac).");
    ImGui::Spacing();
    ImGui::TextUnformatted("Put the game in:");
    DrawFolderInput(editor, "Where should the game go?");

    const fs::path folder = engine::PathFromText(editor.folderText);
    const fs::path game = ExportedGame(folder, project.name);
    const char* problem = ProblemWithName(project.name);
    problem = problem                    ? problem
              : scene == AssetId::None   ? "This project has no scene yet. Save one first."
              : !folder.is_absolute()    ? "Type the whole path of the folder."
              : IsInTheWay(game) ? "Something else with this name is already in this folder."
                                 : nullptr;
    std::error_code ignored;
    const std::string info = problem ? problem
                             : (fs::exists(game, ignored) ? "Replaces " : "Makes ") +
                                   engine::PathText(game.filename());
    ImGui::TextDisabled("%s", info.c_str());
    if (!fs::exists(ExportedProgramOf(editor.projectFolder), ignored)) {
        ImGui::TextDisabled("The first time takes a few minutes, and later ones only seconds.");
    }
    ImGui::BeginDisabled(problem != nullptr);
    const bool start = ImGui::Button("Export");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        CloseDialog(editor);
    } else if (start) {
        CloseDialog(editor);
        AskToSaveBefore(editor, [folder](Editor& e) { StartExport(e, folder); });
    }
}

void DrawRecover(Editor& editor) {
    ImGui::TextUnformatted("The editor closed by itself while the game was being played.\n"
                           "The scene had changes that were not saved.");
    ImGui::Spacing();
    if (ImGui::Button("Bring them back")) {
        CloseDialog(editor);
        Recover(editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Throw them away")) {
        CloseDialog(editor);
        RemoveRecoveryCopy(editor);
    }
}

void DrawDialog(Editor& editor, Dialog dialog, const char* title, void (*draw)(Editor&)) {
    if (editor.dialog == dialog && !ImGui::IsPopupOpen(title)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            {0.5f, 0.5f});
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::Shortcut(ImGuiKey_Escape)) {
            CloseDialog(editor);
        } else {
            draw(editor);
        }
        ImGui::EndPopup();
    }
}

} // namespace

void DrawMenuBar(Editor& editor) {
    Commands commands = ReadShortcuts(editor);
    if (ImGui::BeginMainMenuBar()) {
        DrawMenus(editor, commands);
        DrawPlayButton(editor, commands);
        ImGui::EndMainMenuBar();
    }

    if (commands.newScene) {
        AskToSaveBefore(editor, NewScene);
    }
    if (commands.save) {
        SaveScene(editor);
    }
    if (commands.saveAs && !editor.playing) {
        editor.dialog = Dialog::SaveAs;
    }
    if (commands.undo) {
        Undo(editor);
    }
    if (commands.redo) {
        Redo(editor);
    }
    if (commands.duplicate) {
        DuplicateSelected(editor);
    }
    if (commands.build && !editor.build.IsRunning()) {
        StartBuild(editor);
    }
    if (commands.togglePlay) {
        editor.playing ? StopPlaying(editor) : StartPlaying(editor);
    }
}

void DrawDialogs(Editor& editor) {
    DrawDialog(editor, Dialog::UnsavedChanges, "Unsaved changes", DrawUnsavedChanges);
    DrawDialog(editor, Dialog::SaveAs, "Save scene as", DrawSaveAs);
    DrawDialog(editor, Dialog::ReplaceFiles, "Replace files", DrawReplaceFiles);
    DrawDialog(editor, Dialog::NewProject, "New project", DrawNewProject);
    DrawDialog(editor, Dialog::OpenProject, "Open project", DrawOpenProject);
    DrawDialog(editor, Dialog::NewScript, "New script", DrawNewScript);
    DrawDialog(editor, Dialog::Export, "Export game", DrawExport);
    DrawDialog(editor, Dialog::Recover, "Unsaved changes were found", DrawRecover);
}
