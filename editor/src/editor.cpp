#include "editor.h"

#include <system_error>
#include <utility>

#include "engine/log.h"
#include "engine/path_text.h"
#include "engine/scene_file.h"

using engine::Entity;
using engine::kNoEntity;

namespace fs = std::filesystem;

namespace {

void ShowError(Editor& editor, const std::string& error) {
    editor.message = error;
    engine::LogError(error);
}

// Loads a scene file and keeps the selection if it can.
bool ReadScene(Editor& editor, const fs::path& file) {
    const auto place = FindPlace(editor.world, editor.selected);
    const engine::SceneLoadResult result = engine::LoadScene(file, editor.world);
    if (!result.Ok()) {
        ShowError(editor, result.error);
        return false;
    }
    editor.selected = EntityAt(editor.world, place);
    editor.message = "Opened " + engine::PathText(file.filename());
    for (const std::string& warning : result.warnings) {
        engine::LogWarning(warning);
    }
    if (!result.warnings.empty()) {
        editor.message += " with " + std::to_string(result.warnings.size()) +
                          " problem(s), see the Console. Saving would lose those parts.";
    }
    return true;
}

} // namespace

bool LoadGame(Editor& editor) {
    StopPlaying(editor);
    std::string error;
    if (!editor.module.Load(editor.gameLibrary, error)) {
        ShowError(editor, error);
        return false;
    }
    editor.message = "Loaded " + engine::PathText(editor.gameLibrary.filename());
    return true;
}

bool OpenScene(Editor& editor, const fs::path& file) {
    StopPlaying(editor);
    if (!ReadScene(editor, file)) {
        return false;
    }
    editor.selected = kNoEntity;
    editor.sceneFile = file;
    editor.edited = false;
    editor.history.Start(editor.world);
    return true;
}

void NewScene(Editor& editor) {
    StopPlaying(editor);
    engine::World& world = editor.world;
    world.Clear();
    editor.selected = kNoEntity;

    // Without a camera and a light, a new game would only show darkness.
    const Entity camera = world.CreateEntity("Camera");
    world.Add<engine::Camera>(camera);
    world.Get<engine::Transform>(camera) = {.position = {0, 2, 8}, .rotation = {-8, 0, 0}};
    const Entity sun = world.CreateEntity("Sun");
    world.Add(sun, engine::Light{.type = engine::Light::Type::Directional});
    world.Get<engine::Transform>(sun) = {.position = {0, 5, 0}, .rotation = {-50, 30, 0}};

    editor.sceneFile.clear();
    editor.edited = false;
    editor.history.Start(world);
    editor.message = "New scene";
}

void RevertToSavedScene(Editor& editor) {
    if (editor.sceneFile.empty()) {
        return;
    }
    StopPlaying(editor);
    CommitEdits(editor);
    if (ReadScene(editor, editor.sceneFile)) {
        editor.history.Commit(editor.world, editor.selected);
        editor.history.MarkSaved();
    }
}

bool SaveSceneAs(Editor& editor, const fs::path& file) {
    if (editor.playing) {
        editor.message = "Press Stop before saving.";
        return false;
    }
    std::error_code ignored; // SaveScene reports the problem
    fs::create_directories(file.parent_path(), ignored);
    std::string error;
    if (!engine::SaveScene(editor.world, file, error)) {
        ShowError(editor, error);
        return false;
    }
    CommitEdits(editor);
    editor.history.MarkSaved();
    editor.sceneFile = file;
    editor.nextProjectScan = 0.0; // show the new file right away
    editor.message = "Saved " + engine::PathText(file.filename());
    return true;
}

bool SaveScene(Editor& editor) {
    if (!editor.playing && editor.sceneFile.empty()) {
        editor.dialog = Dialog::SaveAs;
        return false;
    }
    return SaveSceneAs(editor, editor.sceneFile);
}

void AskToSaveBefore(Editor& editor, std::function<void(Editor&)> action) {
    StopPlaying(editor);
    CommitEdits(editor);
    if (editor.history.IsSaved()) {
        action(editor);
        return;
    }
    editor.afterSaving = std::move(action);
    editor.dialog = Dialog::UnsavedChanges;
}

void CommitEdits(Editor& editor) {
    if (!editor.playing) {
        editor.history.Commit(editor.world, editor.selected);
    }
    editor.edited = false;
}

void Undo(Editor& editor) {
    if (editor.playing) {
        return;
    }
    CommitEdits(editor);
    if (editor.history.CanUndo()) {
        editor.selected = editor.history.Undo(editor.world);
        editor.revealSelected = true;
    }
}

void Redo(Editor& editor) {
    if (editor.playing) {
        return;
    }
    CommitEdits(editor);
    if (editor.history.CanRedo()) {
        editor.selected = editor.history.Redo(editor.world);
        editor.revealSelected = true;
    }
}

void StartPlaying(Editor& editor) {
    if (editor.playing || !editor.module.GetGame()) {
        return;
    }
    CommitEdits(editor);
    editor.sceneBeforePlay = engine::SceneToText(editor.world);
    editor.playing = true;
    editor.panelToFront = "Game";
    editor.module.RestartGame();
    editor.module.GetGame()->OnStart(editor.world);
}

void StopPlaying(Editor& editor) {
    if (!editor.playing) {
        return;
    }
    editor.playing = false;
    editor.edited = false;
    editor.panelToFront = "Scene";
    const auto place = FindPlace(editor.world, editor.selected);
    engine::SceneFromText(editor.sceneBeforePlay, editor.world);
    editor.selected = EntityAt(editor.world, place);
}
