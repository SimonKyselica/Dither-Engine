#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/animation.h"
#include "engine/api.h"
#include "engine/image.h"
#include "engine/material.h"
#include "engine/mesh.h"
#include "engine/world.h"

namespace engine {

// How a model file is imported. The editor saves this next to the model.
struct ModelSettings {
    float scale = 1.0f;
    // Degrees. Things look along their -Z here, which is Y in Blender. Characters that
    // look at you in the Front view of Blender need 180.
    float turn = 0.0f;
    // Cuts large triangles into smaller ones. 0 leaves the model as it is.
    // See SplitLongEdges.
    float longestEdge = 1.5f;
    // Gives every object a Collider, so that you can walk on it and not through it.
    // Those that move in an animation get none.
    bool solid = true;
};

// Everything found in a model file. Its parts are named after the file, such as
// "models/room.glb#Door".
struct Model {
    // Why the file could not be used, or empty if all is well.
    std::string error;
    std::vector<std::string> warnings;

    struct Mesh {
        AssetId id = AssetId::None;
        std::vector<MeshPart> parts;
    };
    std::vector<Mesh> meshes;
    std::vector<std::pair<AssetId, Material>> materials;
    std::vector<std::pair<AssetId, ImageData>> textures; // stored inside the file

    // Empty when nothing in the file moves.
    Skeleton skeleton;

    // The objects of the file, below one entity that is named after the file. A
    // file with a single object has only that one entity. If something moves, that
    // entity also has the Animator.
    std::unique_ptr<World> world;

    // Other files that belong to this one, except pictures: the .bin of a .gltf
    // and the .mtl of an .obj.
    std::vector<std::filesystem::path> companions;
};

// Reads a .glb, .gltf or .obj file. The name is the path inside the project
// folder, with forward slashes.
ENGINE_API Model LoadModel(const std::filesystem::path& project, const std::string& name,
                           const ModelSettings& settings = {});

// The materials, pictures and other files that a model needs beside it. Only
// lists files that exist.
ENGINE_API std::vector<std::filesystem::path> FilesNeededBy(const std::filesystem::path& model);

} // namespace engine
