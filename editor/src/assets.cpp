#include "assets.h"

#include <algorithm>
#include <functional>
#include <string>
#include <system_error>
#include <utility>

#include "imgui.h"
#include "ImGuizmo.h"

#include "engine/component_types.h"
#include "engine/files.h"
#include "engine/log.h"
#include "engine/model.h"
#include "engine/path_text.h"
#include "engine/prefab.h"
#include "engine/scene_file.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

constexpr double kSecondsBetweenChecks = 0.5;

// Runs something that gives models or prefabs a new shape, and lets the scene
// follow. The scene is kept as text meanwhile, which contains only what is
// different from the files.
void ReloadWithScene(Editor& editor, const std::function<void()>& reload) {
    if (editor.playing) {
        // Objects of a running game must not be replaced. They show new shapes and
        // pictures at once, and everything else follows after Stop.
        reload();
        editor.physics->ReloadMeshes();
        return;
    }
    const PlaceInTree place = FindPlace(editor.world, editor.selected);
    const std::string scene = SceneToText(editor.world);
    reload();
    const SceneLoadResult result = SceneFromText(scene, editor.world);
    editor.selected = EntityAt(editor.world, place);
    for (const std::string& note : result.notes) {
        LogWarning(note);
    }
}

bool WriteFile(Editor& editor, const fs::path& file, const std::string& text) {
    std::string error;
    if (!WriteWholeFile(file, text, error)) {
        ShowError(editor, error);
        return false;
    }
    editor.nextProjectScan = 0.0;
    return true;
}

// A path that does not exist yet, such as "materials/Door 2.material".
fs::path FreeFile(const Editor& editor, const char* folder, std::string name,
                  const char* extension) {
    for (char& letter : name) {
        // Windows is the strictest, and a project should work on both systems.
        if (static_cast<unsigned char>(letter) < 32 ||
            std::string_view("/\\:*?\"<>|#").find(letter) != std::string_view::npos) {
            letter = '_';
        }
    }
    const std::size_t first = name.find_first_not_of(" .");
    const std::size_t last = name.find_last_not_of(" .");
    name = first == std::string::npos ? "Unnamed" : name.substr(first, last - first + 1);
    fs::path file;
    std::error_code ignored;
    int number = 1;
    do {
        const std::string text = number > 1 ? name + " " + std::to_string(number) : name;
        file = editor.projectFolder / folder / PathFromText(text + extension);
        ++number;
    } while (fs::exists(file, ignored));
    return file;
}

// Whether a prefab is `file`, or has a copy of it somewhere inside.
bool Contains(AssetLibrary& library, AssetId prefab, AssetId file) {
    if (prefab == file) {
        return true;
    }
    World* world = library.FindPrefab(prefab);
    if (!world) {
        return false;
    }
    for (auto [entity, link] : world->View<PrefabLink>().each()) {
        if (link.source != AssetId::None && Contains(library, link.source, file)) {
            return true;
        }
    }
    return false;
}

bool HasCopyBelow(Editor& editor, Entity entity, AssetId file) {
    for (const Entity child : editor.world.Children(entity)) {
        const AssetId source = editor.world.Get<PrefabLink>(child).source;
        if ((source != AssetId::None && Contains(editor.library, source, file)) ||
            HasCopyBelow(editor, child, file)) {
            return true;
        }
    }
    return false;
}

const char* FolderFor(FileKind kind) {
    switch (kind) {
    case FileKind::Picture:
        return "textures";
    case FileKind::Material:
        return "materials";
    case FileKind::Model:
        return "models";
    case FileKind::Prefab:
        return "prefabs";
    case FileKind::Scene:
        return "scenes";
    case FileKind::Sound:
        return "sounds";
    case FileKind::Other:
        break;
    }
    return "";
}

bool StopFirst(Editor& editor) {
    if (editor.playing) {
        editor.message = "Press Stop before changing prefabs.";
    }
    return editor.playing;
}

} // namespace

void UpdateAssets(Editor& editor) {
    const double now = ImGui::GetTime();
    if (now < editor.nextAssetCheck || editor.fileEdit || ImGui::IsAnyItemActive() ||
        ImGuizmo::IsUsingAny()) {
        return; // never in the middle of a change
    }
    editor.nextAssetCheck = now + kSecondsBetweenChecks;
    if (!editor.library.FindChanges()) {
        return;
    }
    CommitEdits(editor);
    std::vector<AssetId> changed;
    ReloadWithScene(editor, [&] { changed = editor.library.Reload(); });
    for (const AssetId file : changed) {
        editor.speakers.Forget(file); // does nothing for other kinds of files
    }
    if (!editor.playing) {
        editor.history.Refresh(editor.world);
    }
    if (!changed.empty()) {
        editor.message = "Updated " + AssetName(changed.front());
        if (changed.size() > 1) {
            editor.message += " and " + std::to_string(changed.size() - 1) + " more";
        }
        Log(editor.message);
    }
}

void SelectFile(Editor& editor, AssetId file) {
    editor.selected = kNoEntity;
    editor.selectedFile = file;
}

// --- Bringing files in ------------------------------------------------------

void ImportFiles(Editor& editor, const std::vector<fs::path>& files) {
    editor.filesToCopy.clear();
    const auto add = [&](const fs::path& from, const fs::path& to) {
        editor.filesToCopy.push_back({from, to.lexically_normal()});
    };
    for (const fs::path& file : files) {
        const FileKind kind = KindOfFile(PathText(file.filename()));
        if (const AssetId known = editor.library.NameOf(file); known != AssetId::None) {
            SelectFile(editor, known); // already in the project
            continue;
        }
        if (kind == FileKind::Other) {
            ShowError(editor, file.extension() == ".blend"
                                  ? "Export .blend files from Blender first: File > Export > glTF "
                                    "2.0 (.glb), into the project's models folder."
                                  : PathText(file.filename()) +
                                        " cannot be used. Models must be .glb, .gltf or .obj, "
                                        "pictures .png, .jpg, .tga or .bmp, and sounds .wav, "
                                        ".ogg or .mp3.");
            continue;
        }
        const fs::path folder = editor.projectFolder / FolderFor(kind);
        add(file, folder / file.filename());
        if (kind != FileKind::Model) {
            continue;
        }
        for (const fs::path& needed : FilesNeededBy(file)) {
            const fs::path place = needed.lexically_relative(file.parent_path());
            const bool below = !place.empty() && *place.begin() != "..";
            add(needed, folder / (below ? place : needed.filename()));
        }
    }

    const bool replaces =
        std::any_of(editor.filesToCopy.begin(), editor.filesToCopy.end(), [](const FileToCopy& c) {
            const auto old = ReadWholeFile(c.to);
            return old && old != ReadWholeFile(c.from);
        });
    if (replaces) {
        editor.dialog = Dialog::ReplaceFiles;
    } else {
        CopyFiles(editor);
    }
}

void CopyFiles(Editor& editor) {
    const std::vector<FileToCopy> copies = std::exchange(editor.filesToCopy, {});
    if (copies.empty()) {
        return;
    }
    for (const FileToCopy& copy : copies) {
        const auto contents = ReadWholeFile(copy.from);
        if (!contents) {
            ShowError(editor, "Cannot read " + PathText(copy.from));
            return;
        }
        if (!WriteFile(editor, copy.to, *contents)) {
            return;
        }
    }
    const AssetId first = editor.library.NameOf(copies.front().to);
    SelectFile(editor, first);
    editor.nextAssetCheck = 0.0;
    editor.message = "Added " + AssetName(first) + ". Drag it from Project into the Scene.";
}

// --- Materials and settings -------------------------------------------------

void FinishFileEdit(Editor& editor) {
    const std::optional<FileChange> change = std::exchange(editor.fileEdit, std::nullopt);
    if (!change || change->before == change->after) {
        return;
    }
    CommitEdits(editor);
    if (!WriteFile(editor, change->file, change->after)) {
        editor.library.ReloadNow(change->asset); // shows what is really in the file
        return;
    }
    if (KindOfFile(AssetName(change->asset)) == FileKind::Material) {
        editor.library.ReloadNow(change->asset);
    } else {
        ReloadWithScene(editor, [&] { editor.library.ReloadNow(change->asset); });
    }
    editor.history.CommitFile(*change);
    if (!editor.playing) {
        editor.history.Refresh(editor.world);
    }
}

void NewMaterialFor(Editor& editor, Entity entity) {
    auto* object = editor.world.TryGet<MeshRenderer>(entity);
    if (!object) {
        return;
    }
    const Material look = editor.renderer.MaterialOf(*object);
    const fs::path file =
        FreeFile(editor, "materials", editor.world.Get<Name>(entity).value, ".material");
    if (!WriteFile(editor, file, FieldsToText(MaterialFields(), &look))) {
        return;
    }
    const AssetId material = editor.library.NameOf(file);
    editor.library.ReloadNow(material);
    object->material = material;
    editor.edited = true;
    editor.message = "Made " + AssetName(material);
}

// --- Prefabs ----------------------------------------------------------------

void MakePrefab(Editor& editor, Entity entity) {
    World& world = editor.world;
    if (StopFirst(editor) || !world.IsValid(entity)) {
        return;
    }
    const fs::path file = FreeFile(editor, "prefabs", world.Get<Name>(entity).value, ".prefab");
    if (!WriteFile(editor, file, PrefabToText(world, entity))) {
        return;
    }
    const AssetId prefab = editor.library.NameOf(file);
    editor.library.ReloadNow(prefab);
    const Entity parent = world.Parent(entity);
    const Entity copy = AddPrefab(world, prefab, parent);
    if (copy == kNoEntity) {
        ShowError(editor, "Cannot read " + AssetName(prefab));
        return;
    }
    world.SetParent(copy, parent, entity); // the same place in the list
    world.Get<Name>(copy) = Name(world.Get<Name>(entity));
    world.Get<Transform>(copy) = Transform(world.Get<Transform>(entity));
    world.DestroyEntity(entity);
    editor.selected = copy;
    editor.revealSelected = true;
    editor.edited = true;
    editor.message = "Made " + AssetName(prefab);
}

void ApplyToPrefab(Editor& editor, Entity copy) {
    World& world = editor.world;
    if (StopFirst(editor) || !world.IsValid(copy)) {
        return;
    }
    const AssetId prefab = world.Get<PrefabLink>(copy).source;
    if (HasCopyBelow(editor, copy, prefab)) {
        ShowError(editor, AssetName(prefab) + " cannot contain itself.");
        return;
    }
    CommitEdits(editor);
    FileChange change{.file = editor.library.PathOf(prefab), .asset = prefab};
    change.before = ReadWholeFile(change.file);
    change.after = PrefabToText(world, copy);
    if (!WriteFile(editor, change.file, change.after)) {
        return;
    }
    // This copy has no differences any more. All others keep theirs.
    editor.selected = ResetToPrefab(world, copy);
    ReloadWithScene(editor, [&] { editor.library.ReloadNow(prefab); });
    editor.history.CommitWithFile(world, editor.selected, std::move(change));
    editor.message = "Saved " + AssetName(prefab);
}
