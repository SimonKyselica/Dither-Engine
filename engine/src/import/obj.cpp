// Reads .obj files. They are simpler than glTF: no parents, no rotation, and the
// material is in a second file.

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <sstream>
#include <utility>

#include "tiny_obj_loader.h"

#include "engine/files.h"
#include "engine/path_text.h"
#include "import/import.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

// Finds the .mtl file. The library's own version cannot open every path on
// Windows, and gives up when the name contains a space.
class MaterialFinder : public tinyobj::MaterialReader {
public:
    explicit MaterialFinder(ImportedFile& file) : file_(file) {}

    bool operator()(const std::string& name, std::vector<tinyobj::material_t>* materials,
                    std::map<std::string, int>* byName, std::string* warning,
                    std::string* error) override {
        fs::path sameName = file_.file;
        sameName.replace_extension(".mtl");
        for (const fs::path& path : {file_.file.parent_path() / PathFromText(name), sameName}) {
            if (const auto text = ReadWholeFile(path)) {
                file_.model.companions.push_back(path);
                std::istringstream stream(*text);
                tinyobj::LoadMtl(byName, materials, &stream, warning, error);
                return true;
            }
        }
        return false;
    }

private:
    ImportedFile& file_;
};

Vec3 ToVec3(const tinyobj::real_t* numbers) {
    return {numbers[0], numbers[1], numbers[2]};
}

Material ReadMaterial(ImportedFile& file, const tinyobj::material_t& source, bool fromBlender) {
    // Blender writes the same numbers as in glTF. Other programs write colours
    // as they look on the screen.
    const auto color = [fromBlender](const tinyobj::real_t* numbers) {
        return fromBlender ? LightToBrightness(ToVec3(numbers)) : ToVec3(numbers);
    };
    Material material;
    material.opacity = 1.0f;
    material.tint = color(source.diffuse);
    if (!source.diffuse_texname.empty()) {
        material.texture = file.FindTexture(source.diffuse_texname);
        material.tint = {1.0f, 1.0f, 1.0f}; // many programs write a useless grey here
    }
    if (source.dissolve < 0.99f) {
        material.blend = Material::Blend::Glass;
        material.opacity = source.dissolve;
    }
    const Vec3 glow = color(source.emission);
    if (glow != Vec3{}) {
        material.lit = false;
        if (material.texture == AssetId::None && material.tint == Vec3{}) {
            material.tint = glow;
        }
    }
    return material;
}

} // namespace

void ReadObj(ImportedFile& file) {
    const auto text = ReadWholeFile(file.file);
    if (!text) {
        file.model.error = "The file cannot be read.";
        return;
    }
    const bool fromBlender = text->starts_with("# Blender");

    tinyobj::attrib_t points;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warning;
    std::string error;
    std::istringstream stream(*text);
    MaterialFinder finder(file);
    const bool cutIntoTriangles = true;
    if (!tinyobj::LoadObj(&points, &shapes, &materials, &warning, &error, &stream, &finder,
                          cutIntoTriangles)) {
        file.model.error = "This is not a valid .obj file. " + error;
        return;
    }
    if (text->find("mtllib") != std::string::npos && file.model.companions.empty()) {
        file.Warn("The .mtl file with the materials is missing.");
    }
    for (const tinyobj::material_t& material : materials) {
        file.model.materials.emplace_back(file.NewId(material.name),
                                          ReadMaterial(file, material, fromBlender));
    }

    for (const tinyobj::shape_t& shape : shapes) {
        const std::string name =
            shape.name.empty() ? "Object " + std::to_string(file.objects.size() + 1) : shape.name;
        // One part per material, in the order they first appear.
        std::vector<int> partMaterials;
        std::vector<MeshPart> parts;
        std::vector<std::map<std::array<int, 3>, std::uint32_t>> known;
        bool missingNormals = false;
        bool damaged = false;
        const auto& indices = shape.mesh.indices;
        for (std::size_t i = 0; i < indices.size() && !damaged; ++i) {
            const int material = shape.mesh.material_ids[i / 3];
            const auto found = std::find(partMaterials.begin(), partMaterials.end(), material);
            const auto part = static_cast<std::size_t>(found - partMaterials.begin());
            if (found == partMaterials.end()) {
                partMaterials.push_back(material);
                parts.emplace_back();
                known.emplace_back();
                if (material >= 0) {
                    parts[part].material =
                        file.model.materials[static_cast<std::size_t>(material)].first;
                }
            }
            const tinyobj::index_t& corner = indices[i];
            const auto exists = [](int index, const std::vector<tinyobj::real_t>& list,
                                   std::size_t size) {
                return index >= 0 && (static_cast<std::size_t>(index) + 1) * size <= list.size();
            };
            if (!exists(corner.vertex_index, points.vertices, 3)) {
                damaged = true;
                break;
            }
            MeshData& mesh = parts[part].data;
            const auto [place, isNew] = known[part].try_emplace(
                {corner.vertex_index, corner.normal_index, corner.texcoord_index},
                static_cast<std::uint32_t>(mesh.vertices.size()));
            if (isNew) {
                Vertex vertex;
                const auto point = static_cast<std::size_t>(corner.vertex_index) * 3;
                vertex.position = ToVec3(&points.vertices[point]);
                if (point + 3 <= points.colors.size()) {
                    vertex.color = ToVec3(&points.colors[point]);
                }
                if (exists(corner.normal_index, points.normals, 3)) {
                    vertex.normal = Normalize(
                        ToVec3(&points.normals[static_cast<std::size_t>(corner.normal_index) * 3]));
                } else {
                    missingNormals = true;
                }
                if (exists(corner.texcoord_index, points.texcoords, 2)) {
                    const auto uv = static_cast<std::size_t>(corner.texcoord_index) * 2;
                    Vec2 value{points.texcoords[uv], points.texcoords[uv + 1]};
                    if (material >= 0) {
                        const auto& option =
                            materials[static_cast<std::size_t>(material)].diffuse_texopt;
                        value = {value.x * option.scale[0] + option.origin_offset[0],
                                 value.y * option.scale[1] + option.origin_offset[1]};
                    }
                    vertex.uv = {value.x, 1.0f - value.y}; // counted from the bottom
                }
                mesh.vertices.push_back(vertex);
            }
            mesh.indices.push_back(place->second);
        }
        if (damaged) {
            file.Warn("\"" + name + "\" is damaged and was left out.");
            continue;
        }
        if (parts.empty()) {
            continue;
        }
        if (missingNormals) {
            for (MeshPart& part : parts) {
                MakeFlat(part.data);
            }
        }
        file.objects.push_back({.name = name, .mesh = static_cast<int>(file.meshNames.size())});
        file.meshNames.push_back(name);
        file.model.meshes.push_back({.parts = std::move(parts)});
    }

    // The file does not say where the middle of each object is. Without one, a
    // door would turn around the corner of the room. A single object keeps the
    // middle of the file.
    if (file.objects.size() < 2) {
        return;
    }
    for (std::size_t i = 0; i < file.objects.size(); ++i) {
        std::vector<MeshPart>& parts = file.model.meshes[i].parts;
        Vec3 low = parts[0].data.vertices[0].position;
        Vec3 high = low;
        for (const MeshPart& part : parts) {
            for (const Vertex& vertex : part.data.vertices) {
                const Vec3 p = vertex.position;
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
        }
        const Vec3 middle = (low + high) * 0.5f;
        file.objects[i].transform.position = middle;
        for (MeshPart& part : parts) {
            for (Vertex& vertex : part.data.vertices) {
                vertex.position = vertex.position - middle;
            }
        }
    }
}

} // namespace engine
