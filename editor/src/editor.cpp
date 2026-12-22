#include "editor.h"

#include <algorithm>
#include <system_error>
#include <vector>

#include "engine/path_text.h"
#include "engine/scene_file.h"
#include "raylib.h"

using engine::Entity;
using engine::kNoEntity;

namespace {

const std::vector<Entity>& Siblings(engine::World& world, Entity parent) {
    return parent == kNoEntity ? world.Roots() : world.Children(parent);
}

// Loading a scene gives all entities new IDs. To keep the selection, remember
// its place in the tree: "third at the top, then the first child".
std::vector<std::size_t> PlaceInTree(engine::World& world, Entity entity) {
    std::vector<std::size_t> place;
    while (world.IsValid(entity)) {
        const Entity parent = world.Parent(entity);
        const auto& siblings = Siblings(world, parent);
        const auto position = std::find(siblings.begin(), siblings.end(), entity);
        place.insert(place.begin(), static_cast<std::size_t>(position - siblings.begin()));
        entity = parent;
    }
    return place;
}

Entity EntityAt(engine::World& world, const std::vector<std::size_t>& place) {
    Entity entity = kNoEntity;
    for (const std::size_t index : place) {
        const auto& siblings = Siblings(world, entity);
        if (index >= siblings.size()) {
            return kNoEntity;
        }
        entity = siblings[index];
    }
    return entity;
}

} // namespace

void LoadGame(Editor& editor) {
    if (!editor.module.Load(editor.gameLibrary, editor.gameError)) {
        TraceLog(LOG_ERROR, "%s", editor.gameError.c_str());
    }
}

bool OpenScene(Editor& editor) {
    StopPlaying(editor); // in case the file cannot be opened
    const auto place = PlaceInTree(editor.world, editor.selected);
    const engine::SceneLoadResult result = engine::LoadScene(editor.sceneFile, editor.world);
    if (!result.Ok()) {
        editor.message = result.error;
        TraceLog(LOG_ERROR, "%s", result.error.c_str());
        return false;
    }
    editor.sceneOpened = true;
    editor.selected = EntityAt(editor.world, place);
    editor.message = "Opened " + engine::PathText(editor.sceneFile.filename());
    for (const std::string& warning : result.warnings) {
        TraceLog(LOG_WARNING, "%s", warning.c_str());
    }
    if (!result.warnings.empty()) {
        editor.message += " with " + std::to_string(result.warnings.size()) +
                          " problem(s), see the terminal. Saving would lose those parts.";
    }
    return true;
}

void SaveScene(Editor& editor) {
    if (editor.playing) {
        editor.message = "Press Stop before saving.";
        return;
    }
    std::error_code ignored;
    if (!editor.sceneOpened && std::filesystem::exists(editor.sceneFile, ignored)) {
        editor.message = "Not saved: this would replace a scene that could not be opened.";
        return;
    }
    std::string error;
    if (engine::SaveScene(editor.world, editor.sceneFile, error)) {
        editor.message = "Saved " + engine::PathText(editor.sceneFile.filename());
    } else {
        editor.message = error;
        TraceLog(LOG_ERROR, "%s", error.c_str());
    }
}

void StartPlaying(Editor& editor) {
    if (editor.playing || !editor.module.GetGame()) {
        return;
    }
    editor.sceneBeforePlay = engine::SceneToText(editor.world);
    editor.playing = true;
    editor.module.RestartGame();
    editor.module.GetGame()->OnStart(editor.world);
}

void StopPlaying(Editor& editor) {
    if (!editor.playing) {
        return;
    }
    editor.playing = false;
    const auto place = PlaceInTree(editor.world, editor.selected);
    engine::SceneFromText(editor.sceneBeforePlay, editor.world);
    editor.selected = EntityAt(editor.world, place);
}
