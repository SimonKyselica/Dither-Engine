#pragma once

#include <filesystem>
#include <memory>
#include <vector>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/files.h"
#include "engine/model.h"
#include "engine/prefab.h"
#include "engine/renderer.h"

namespace engine {

// Loads the files of a project: pictures, materials, models and prefabs. An asset
// has the name of its file inside the project, such as "textures/brick.png".
//
// Files are read when something needs them for the first time. When a file
// changes, for example because you exported from Blender again, it is read again:
//
//   if (library.FindChanges()) {
//       const std::string scene = SceneToText(world);
//       library.Reload();
//       SceneFromText(scene, world); // gives copies of prefabs their new shape
//   }
class AssetLibrary : public PrefabSource {
public:
    ENGINE_API explicit AssetLibrary(Renderer& renderer);
    ENGINE_API ~AssetLibrary() override;
    AssetLibrary(const AssetLibrary&) = delete;
    AssetLibrary& operator=(const AssetLibrary&) = delete;

    ENGINE_API void Open(const std::filesystem::path& project);

    // All files of one kind, sorted by name. FindChanges keeps this up to date.
    ENGINE_API const std::vector<AssetId>& Files(FileKind kind) const;

    ENGINE_API std::filesystem::path PathOf(AssetId file) const;

    // The name of a file, or None if it is outside the project.
    ENGINE_API AssetId NameOf(const std::filesystem::path& file) const;

    // Reads the file behind an asset, unless that has already been tried. Parts of
    // a model, such as "models/room.glb#Door", load the whole model.
    ENGINE_API void Load(AssetId asset);

    // Works for prefabs and models.
    ENGINE_API World* FindPrefab(AssetId prefab) override;

    // The contents of a model, or nullptr if it cannot be read. Only the shapes
    // and pictures are missing, because the renderer has them.
    struct ModelInfo {
        ModelSettings settings;
        int objects = 0;
        int triangles = 0;
        int materials = 0;
        int pictures = 0;
    };
    ENGINE_API const ModelInfo* InfoAbout(AssetId model);

    // Where the import settings of a model are saved.
    ENGINE_API std::filesystem::path SettingsFileOf(AssetId model) const;

    // Looks at the project folder. Returns true when a file that is in use was
    // changed, added or removed, so that Reload has something to do. A file that
    // is still being written counts only once it is finished.
    ENGINE_API bool FindChanges();

    // Reads the changed files again and returns their names.
    ENGINE_API std::vector<AssetId> Reload();

    // Reads one file again right now, for changes made by the program itself.
    ENGINE_API void ReloadNow(AssetId file);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
