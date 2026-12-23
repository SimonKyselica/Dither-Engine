#pragma once

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "engine/matrix.h"
#include "engine/model.h"

namespace engine {

// What a file format has to provide. BuildModel does the rest.
struct ImportedObject {
    std::string name;
    int parent = -1; // position in the list; parents come before their children
    Transform transform;
    int mesh = -1; // position in ImportedFile::meshes
    // Follows the bones. Its place is a part of the mesh already.
    bool moves = false;
};

struct ImportedFile {
    std::filesystem::path file;
    std::filesystem::path project;
    std::string assetName; // such as "models/room.glb"
    Model model;           // without ids for the meshes, and without the world
    std::vector<std::string> meshNames;
    std::vector<ImportedObject> objects;
    std::set<std::string> usedNames;

    // Files the model mentions, whether they exist or not.
    std::vector<std::filesystem::path> mentioned;

    // A name such as "models/room.glb#Door" that was not used before.
    AssetId NewId(const std::string& name);

    // Finds a picture that is a separate file. Models often remember the path
    // from another computer, so this also looks beside the model and in the
    // project's textures folder.
    AssetId FindTexture(std::string path);

    void Warn(const std::string& text) { model.warnings.push_back(text); }
};

void ReadGltf(ImportedFile& file);
void ReadObj(ImportedFile& file);

// Colours in glTF count light, while pictures and the PS1 count brightness as
// the eye sees it. This changes the first kind into the second.
Vec3 LightToBrightness(Vec3 color);

} // namespace engine
