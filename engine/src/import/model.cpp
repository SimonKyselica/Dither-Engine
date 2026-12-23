#include "engine/model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

#include "engine/files.h"
#include "engine/path_text.h"
#include "import/import.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

// Stops a huge floor from becoming millions of triangles.
constexpr float kMostTriangles = 20000.0f;

std::string LowerExtension(const fs::path& file) {
    std::string extension = PathText(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension;
}

// The path inside the project with forward slashes, or an empty text if the
// file is somewhere else.
std::string NameInProject(const fs::path& project, const fs::path& file) {
    const fs::path relative = file.lexically_normal().lexically_relative(project.lexically_normal());
    if (relative.empty() || *relative.begin() == "..") {
        return {};
    }
    return GenericPathText(relative);
}

float LargestScale(const Matrix4& matrix) {
    return std::max({Length(matrix.axes[0]), Length(matrix.axes[1]), Length(matrix.axes[2])});
}

// The edge length to cut to. It grows when there would be too many triangles.
float SensibleEdge(const std::vector<MeshPart>& parts, float longest, float scale) {
    float area = 0.0f;
    float around = 0.0f; // the length of all edges together
    for (const MeshPart& part : parts) {
        const std::vector<Vertex>& vertices = part.data.vertices;
        const std::vector<std::uint32_t>& indices = part.data.indices;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            const Vec3 a = vertices[indices[i]].position * scale;
            const Vec3 b = vertices[indices[i + 1]].position * scale;
            const Vec3 c = vertices[indices[i + 2]].position * scale;
            area += Length(Cross(b - a, c - a)) * 0.5f;
            around += Length(b - a) + Length(c - b) + Length(a - c);
        }
    }
    while (area / (longest * longest) * 4.0f + around / longest > kMostTriangles &&
           std::isfinite(area) && std::isfinite(around)) {
        longest *= 1.5f;
    }
    return longest;
}

// Moves everything that happens in a model to a place where it is larger and turned.
void PlaceSkeleton(Skeleton& skeleton, float scale, float turn) {
    const Matrix4 turned = ToMatrix({.rotation = {0, turn, 0}});
    const Matrix4 back = ToMatrix({.rotation = {0, -turn, 0}});
    const auto change = [&](BonePlace& place, int parent) {
        place.position = place.position * scale;
        if (parent < 0) { // all others turn with their parents
            place.position = turned.Point(place.position);
            place.rotation = FromDegrees({0, turn, 0}) * place.rotation;
        }
    };
    for (Bone& bone : skeleton.bones) {
        change(bone.rest, bone.parent);
    }
    for (Animation& animation : skeleton.animations) {
        for (std::size_t i = 0; i < animation.places.size(); ++i) {
            change(animation.places[i], skeleton.bones[i % skeleton.bones.size()].parent);
        }
    }
    for (Joint& joint : skeleton.joints) {
        joint.toBone.origin = joint.toBone.origin * scale;
        joint.toBone = joint.toBone * back;
    }
}

// What a new copy of the model does: nothing special, if there is such an animation.
std::string FirstAnimation(const Skeleton& skeleton) {
    for (const Animation& animation : skeleton.animations) {
        std::string lower = animation.name;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find("idle") != std::string::npos) {
            return animation.name;
        }
    }
    return skeleton.animations.front().name;
}

ImportedFile ReadFile(const fs::path& project, const std::string& name) {
    ImportedFile file;
    file.project = project;
    file.assetName = name;
    file.file = project / PathFromText(name);
    if (!FileExists(file.file)) {
        file.model.error = "The file does not exist.";
        return file;
    }
    const std::string extension = LowerExtension(file.file);
    if (extension == ".glb" || extension == ".gltf") {
        ReadGltf(file);
    } else if (extension == ".obj") {
        ReadObj(file);
    } else {
        file.model.error = "Models must be .glb, .gltf or .obj files.";
    }
    return file;
}

} // namespace

AssetId ImportedFile::NewId(const std::string& name) {
    const std::string base = assetName + "#" + name;
    std::string id = base;
    for (int number = 2; !usedNames.insert(id).second; ++number) {
        id = base + " (" + std::to_string(number) + ")";
    }
    return Asset(id);
}

AssetId ImportedFile::FindTexture(std::string path) {
    // Windows programs write backslashes, which mean nothing on a Mac.
    std::replace(path.begin(), path.end(), '\\', '/');
    const fs::path wanted = PathFromText(path);
    const fs::path folder = file.parent_path();
    const fs::path direct = wanted.is_absolute() ? wanted : folder / wanted;
    mentioned.push_back(direct);
    for (const fs::path& place :
         {direct, folder / wanted.filename(), project / "textures" / wanted.filename()}) {
        if (const std::string name = NameInProject(project, place); !name.empty() && FileExists(place)) {
            mentioned.push_back(place);
            return Asset(name);
        }
    }
    // Shows up as missing until somebody adds the file.
    Warn("The picture \"" + PathText(wanted.filename()) +
         "\" is not in the project. Put it next to the model or in the textures folder.");
    return Asset(NameInProject(project, folder / wanted.filename()));
}

Vec3 LightToBrightness(Vec3 color) {
    const auto convert = [](float value) {
        value = std::clamp(value, 0.0f, 1.0f);
        if (value == 1.0f) {
            return 1.0f; // the formula gives 0.99999994
        }
        return value <= 0.0031308f ? value * 12.92f
                                   : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    };
    return {convert(color.x), convert(color.y), convert(color.z)};
}

Model LoadModel(const fs::path& project, const std::string& name, const ModelSettings& settings) {
    ImportedFile file = ReadFile(project, name);
    Model& model = file.model;
    if (!model.error.empty()) {
        return std::move(model);
    }
    if (std::none_of(model.meshes.begin(), model.meshes.end(),
                     [](const Model::Mesh& mesh) { return !mesh.parts.empty(); })) {
        model.error = "There is no visible object in this file.";
        return std::move(model);
    }
    const float scale = settings.scale > 0.0f ? settings.scale : 1.0f;
    const Matrix4 turn = ToMatrix({.rotation = {0, settings.turn, 0}});
    const Matrix4 resize = ToMatrix({.scale = {scale, scale, scale}});
    std::vector<Matrix4> placements(model.meshes.size(), resize);
    for (ImportedObject& object : file.objects) {
        object.transform.position = object.transform.position * scale;
        if (object.moves) {
            placements[static_cast<std::size_t>(object.mesh)] = turn * resize;
        } else if (object.parent < 0 && settings.turn != 0.0f) {
            object.transform = ToTransform(turn * ToMatrix(object.transform));
        }
    }
    PlaceSkeleton(model.skeleton, scale, settings.turn);

    // A single object needs no extra entity around it. Its place in the file
    // becomes part of the shape.
    const bool single = file.objects.size() == 1 && file.objects[0].mesh >= 0;
    if (single && !file.objects[0].moves) {
        placements[static_cast<std::size_t>(file.objects[0].mesh)] =
            ToMatrix(file.objects[0].transform) * resize;
    }

    // How large each mesh is shown, to cut its triangles to a useful size.
    std::vector<float> shown(model.meshes.size(), 0.0f);
    std::vector<Matrix4> matrices;
    for (const ImportedObject& object : file.objects) {
        const Matrix4 own = single ? Matrix4{} : ToMatrix(object.transform);
        matrices.push_back(object.parent < 0
                               ? own
                               : matrices[static_cast<std::size_t>(object.parent)] * own);
        if (object.mesh >= 0) {
            float& largest = shown[static_cast<std::size_t>(object.mesh)];
            largest = std::max(largest, LargestScale(matrices.back()));
        }
    }
    for (std::size_t i = 0; i < model.meshes.size(); ++i) {
        Model::Mesh& mesh = model.meshes[i];
        if (mesh.parts.empty()) {
            continue;
        }
        mesh.id = file.NewId(file.meshNames[i]);
        for (MeshPart& part : mesh.parts) {
            TransformMesh(part.data, placements[i]);
        }
        if (settings.longestEdge > 0.0f && shown[i] > 0.0f) {
            const float edge = SensibleEdge(mesh.parts, settings.longestEdge, shown[i]);
            for (MeshPart& part : mesh.parts) {
                SplitLongEdges(part.data, edge, shown[i]);
            }
        }
    }

    model.world = std::make_unique<World>();
    World& world = *model.world;
    const Entity top = world.CreateEntity(PathText(file.file.stem()));
    const auto addMesh = [&](Entity entity, const ImportedObject& object) {
        if (object.mesh >= 0 &&
            !model.meshes[static_cast<std::size_t>(object.mesh)].parts.empty()) {
            const Model::Mesh& shape = model.meshes[static_cast<std::size_t>(object.mesh)];
            world.Add(entity, MeshRenderer{.mesh = shape.id});
            if (settings.solid && !object.moves) {
                world.Add(entity, ColliderAround(BoundsOf(shape.parts)));
            }
        }
    };
    if (!model.skeleton.animations.empty()) {
        // It plays from the start, so that you see at once that it can move.
        world.Add(top, Animator{.animation = FirstAnimation(model.skeleton)});
    }
    if (single) {
        addMesh(top, file.objects[0]);
        return std::move(model);
    }
    std::vector<Entity> entities;
    for (const ImportedObject& object : file.objects) {
        const Entity parent =
            object.parent < 0 ? top : entities[static_cast<std::size_t>(object.parent)];
        const Entity entity = world.CreateEntity(object.name, parent);
        world.Get<Transform>(entity) = object.transform;
        addMesh(entity, object);
        entities.push_back(entity);
    }
    return std::move(model);
}

std::vector<fs::path> FilesNeededBy(const fs::path& model) {
    ImportedFile file = ReadFile(model.parent_path(), PathText(model.filename()));
    std::vector<fs::path> needed;
    for (const auto* list : {&file.model.companions, &file.mentioned}) {
        for (const fs::path& path : *list) {
            if (FileExists(path) && std::find(needed.begin(), needed.end(), path) == needed.end()) {
                needed.push_back(path);
            }
        }
    }
    return needed;
}

} // namespace engine
