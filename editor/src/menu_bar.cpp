#include "menu_bar.h"

#include <algorithm>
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

namespace fs = std::filesystem;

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

struct Commands {
    bool newScene, save, saveAs, undo, redo, duplicate, togglePlay;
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
    return {
        .newScene = pressed(kNew),
        .save = pressed(kSave),
        .saveAs = pressed(kSaveAs),
        .undo = pressed(kUndo, ImGuiInputFlags_Repeat),
        .redo = pressed(kRedo, ImGuiInputFlags_Repeat) ||
                pressed(kRedoWindows, ImGuiInputFlags_Repeat),
        .duplicate = pressed(kDuplicate),
        .togglePlay = pressed(kPlay),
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
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Game")) {
        AddMenuItem(editor.playing ? "Stop playing" : "Start playing", kPlay, commands.togglePlay,
                    editor.module.GetGame() != nullptr);
        if (ImGui::MenuItem("Reload game code")) {
            LoadGame(editor);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Put all panels back")) {
            editor.resetLayout = true;
        }
        ImGui::EndMenu();
    }
}

void DrawPlayButton(Editor& editor, Commands& commands) {
    ImGui::Separator();
    if (editor.playing) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.2f, 1.0f));
    }
    commands.togglePlay |= ImGui::MenuItem(editor.playing ? "Stop" : "Play", nullptr, false,
                                           editor.module.GetGame() != nullptr);
    if (editor.playing) {
        ImGui::PopStyleColor();
    }
    if (editor.module.HasNewBuild()) {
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

// Returns what is wrong with a file name, or nullptr. Windows is the strictest,
// and a project should work on both systems.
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
    if (commands.togglePlay) {
        editor.playing ? StopPlaying(editor) : StartPlaying(editor);
    }
}

void DrawDialogs(Editor& editor) {
    DrawDialog(editor, Dialog::UnsavedChanges, "Unsaved changes", DrawUnsavedChanges);
    DrawDialog(editor, Dialog::SaveAs, "Save scene as", DrawSaveAs);
    DrawDialog(editor, Dialog::ReplaceFiles, "Replace files", DrawReplaceFiles);
}
