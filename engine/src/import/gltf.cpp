// Reads .glb and .gltf files, the best way to bring models from Blender.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>

#include "external/cgltf.h"

#include "engine/files.h"
#include "engine/path_text.h"
#include "import/gltf_animation.h"
#include "import/import.h"

namespace fs = std::filesystem;

namespace engine {
namespace {

std::string TextOr(const char* text, const std::string& otherwise) {
    return text && *text ? text : otherwise;
}

// Lets cgltf read files through our own functions. Its own ones cannot open
// paths with letters like "ž" on Windows.
cgltf_result ReadForCgltf(const cgltf_memory_options*, const cgltf_file_options*, const char* path,
                          cgltf_size* size, void** data) {
    const auto contents = ReadWholeFile(PathFromText(path));
    if (!contents) {
        return cgltf_result_file_not_found;
    }
    if (*size > contents->size()) {
        return cgltf_result_data_too_short;
    }
    *size = contents->size();
    *data = std::malloc(std::max<std::size_t>(contents->size(), 1));
    if (!*data) {
        return cgltf_result_out_of_memory;
    }
    std::copy(contents->begin(), contents->end(), static_cast<char*>(*data));
    return cgltf_result_success;
}

void ReleaseForCgltf(const cgltf_memory_options*, const cgltf_file_options*, void* data,
                     cgltf_size) {
    std::free(data);
}

const char* Explain(cgltf_result result) {
    switch (result) {
    case cgltf_result_data_too_short:
        return "The file is incomplete.";
    case cgltf_result_unknown_format:
    case cgltf_result_invalid_json:
    case cgltf_result_invalid_gltf:
        return "This is not a valid glTF file.";
    case cgltf_result_legacy_gltf:
        return "This file uses the old glTF 1.0. Export it again as glTF 2.0.";
    case cgltf_result_file_not_found:
        return "The .bin file that belongs to this model is missing.";
    default:
        return "The file cannot be read.";
    }
}

// Returns why the file needs something that this engine does not have.
std::string UnsupportedFeature(const cgltf_data& data) {
    for (cgltf_size i = 0; i < data.extensions_required_count; ++i) {
        const std::string_view name = data.extensions_required[i];
        if (name == "KHR_draco_mesh_compression" || name == "EXT_meshopt_compression") {
            return "The model is compressed. Switch off \"Compression\" when you export it.";
        }
        if (!name.starts_with("KHR_materials_") && name != "KHR_texture_transform" &&
            name != "KHR_mesh_quantization" && name != "KHR_lights_punctual") {
            return "The model needs \"" + std::string(name) + "\", which this engine cannot read.";
        }
    }
    return {};
}

class GltfReader {
public:
    GltfReader(ImportedFile& file, const cgltf_data& data, const cgltf_options& options)
        : file_(file), data_(data), options_(options) {}

    void Read() {
        for (cgltf_size i = 0; i < data_.images_count; ++i) {
            textures_.push_back(ReadImage(data_.images[i], i));
        }
        for (cgltf_size i = 0; i < data_.materials_count; ++i) {
            ReadMaterial(data_.materials[i], i);
        }
        for (cgltf_size i = 0; i < data_.meshes_count; ++i) {
            ReadMesh(data_.meshes[i], i);
        }
        const cgltf_scene* scene = data_.scene ? data_.scene : data_.scenes;
        std::vector<const cgltf_node*> roots;
        for (cgltf_size i = 0; scene && i < scene->nodes_count; ++i) {
            roots.push_back(scene->nodes[i]);
        }
        for (cgltf_size i = 0; !scene && i < data_.nodes_count; ++i) {
            if (!data_.nodes[i].parent) {
                roots.push_back(&data_.nodes[i]);
            }
        }
        GltfSkeleton skeleton(file_, data_, roots);
        for (const cgltf_node* root : roots) {
            ReadNode(*root, -1, skeleton);
        }
        ConnectWithBones(skeleton);
        skeleton.ReadAnimations();
    }

private:
    AssetId ReadImage(const cgltf_image& image, cgltf_size index) {
        const std::string uri = image.uri ? image.uri : "";
        const std::string name = TextOr(image.name, "Picture " + std::to_string(index + 1));
        std::string bytes;
        if (image.buffer_view) {
            const auto* start = static_cast<const char*>(image.buffer_view->buffer->data);
            if (!start) {
                return AssetId::None;
            }
            bytes.assign(start + image.buffer_view->offset, image.buffer_view->size);
        } else if (uri.starts_with("data:")) {
            // The picture is written as text inside the JSON.
            const std::size_t comma = uri.find(',');
            if (comma == std::string::npos) {
                return AssetId::None;
            }
            const std::size_t length = uri.size() - comma - 1;
            const std::size_t padding = uri.ends_with("==") ? 2 : uri.ends_with("=") ? 1 : 0;
            const std::size_t size = length / 4 * 3 - std::min(padding, length / 4 * 3);
            void* decoded = nullptr;
            if (cgltf_load_buffer_base64(&options_, size, uri.c_str() + comma + 1, &decoded) !=
                cgltf_result_success) {
                file_.Warn("The picture \"" + name + "\" is damaged.");
                return AssetId::None;
            }
            bytes.assign(static_cast<const char*>(decoded), size);
            std::free(decoded);
        } else if (!uri.empty()) {
            std::string path = uri;
            path.resize(cgltf_decode_uri(path.data())); // "%20" becomes a space
            return file_.FindTexture(path);
        } else {
            return AssetId::None;
        }
        std::string error;
        auto picture = DecodeImage(bytes, error);
        if (!picture) {
            file_.Warn("The picture \"" + name + "\" cannot be used: " + error);
            return AssetId::None;
        }
        const AssetId id = file_.NewId(name);
        file_.model.textures.emplace_back(id, std::move(*picture));
        return id;
    }

    AssetId TextureOf(const cgltf_texture_view& view) const {
        const cgltf_image* image = view.texture ? view.texture->image : nullptr;
        return image ? textures_[static_cast<std::size_t>(image - data_.images)] : AssetId::None;
    }

    void ReadMaterial(const cgltf_material& source, cgltf_size index) {
        Material material;
        const auto& surface = source.pbr_metallic_roughness;
        const float* color = surface.base_color_factor;
        material.texture = TextureOf(surface.base_color_texture);
        material.tint = LightToBrightness({color[0], color[1], color[2]});
        material.twoSided = source.double_sided;
        material.opacity = 1.0f;
        material.blend = Material::Blend::Solid;
        if (source.alpha_mode == cgltf_alpha_mode_mask) {
            material.blend = Material::Blend::Cutout;
        } else if (source.alpha_mode == cgltf_alpha_mode_blend) {
            // Blender also uses this for fences and leaves, where the texture
            // alone decides what is see-through.
            material.blend = color[3] < 0.99f ? Material::Blend::Glass : Material::Blend::Cutout;
            material.opacity = color[3];
        }
        if (source.has_transmission && source.transmission.transmission_factor > 0.5f) {
            material.blend = Material::Blend::Glass;
            material.opacity = 0.5f;
        }

        const float* glow = source.emissive_factor;
        if (source.unlit) {
            material.lit = false;
        } else if (std::max({glow[0], glow[1], glow[2]}) > 0.0f) {
            material.lit = false;
            // Its own light replaces a black surface. Otherwise the surface is
            // simply shown at full brightness.
            if (std::max({color[0], color[1], color[2]}) < 0.01f) {
                material.tint = LightToBrightness({glow[0], glow[1], glow[2]});
                material.texture = TextureOf(source.emissive_texture);
            } else if (material.texture == AssetId::None) {
                material.texture = TextureOf(source.emissive_texture);
            }
        }
        const AssetId id =
            file_.NewId(TextOr(source.name, "Material " + std::to_string(index + 1)));
        file_.model.materials.emplace_back(id, material);
    }

    void ReadMesh(const cgltf_mesh& source, cgltf_size index) {
        const std::string name = TextOr(source.name, "Mesh " + std::to_string(index + 1));
        Model::Mesh mesh;
        for (cgltf_size i = 0; i < source.primitives_count; ++i) {
            const cgltf_primitive& part = source.primitives[i];
            if (part.type != cgltf_primitive_type_triangles) {
                continue; // loose points and edges have no surface
            }
            MeshPart result;
            if (!ReadTriangles(part, result.data)) {
                file_.Warn("A part of \"" + name + "\" is damaged and was left out.");
                continue;
            }
            if (result.data.indices.empty()) {
                continue;
            }
            if (part.material) {
                const auto material = static_cast<std::size_t>(part.material - data_.materials);
                result.material = file_.model.materials[material].first;
            }
            mesh.parts.push_back(std::move(result));
        }
        file_.meshNames.push_back(name);
        file_.model.meshes.push_back(std::move(mesh));
    }

    // Which bones the corners follow. Empty if there are none.
    static std::vector<JointShares> ReadJoints(const cgltf_primitive& part, std::size_t count) {
        const std::vector<float> joints =
            ReadNumbers(cgltf_find_accessor(&part, cgltf_attribute_type_joints, 0), 4);
        const std::vector<float> shares =
            ReadNumbers(cgltf_find_accessor(&part, cgltf_attribute_type_weights, 0), 4);
        if (joints.size() != count * 4 || shares.size() != count * 4) {
            return {};
        }
        std::vector<JointShares> result(count);
        for (std::size_t i = 0; i < count; ++i) {
            const float sum =
                shares[i * 4] + shares[i * 4 + 1] + shares[i * 4 + 2] + shares[i * 4 + 3];
            for (std::size_t n = 0; sum > 0.0f && n < 4; ++n) {
                result[i].joints[n] = static_cast<std::uint16_t>(joints[i * 4 + n]);
                result[i].shares[n] = shares[i * 4 + n] / sum;
            }
        }
        return result;
    }

    // The painted colours, three numbers per corner.
    static std::vector<float> ReadColors(const cgltf_primitive& part) {
        std::vector<float> best;
        for (int set = 0; set < 4; ++set) {
            const cgltf_accessor* accessor =
                cgltf_find_accessor(&part, cgltf_attribute_type_color, set);
            if (!accessor) {
                break;
            }
            const cgltf_size size = cgltf_num_components(accessor->type);
            const std::vector<float> all = ReadNumbers(accessor, size);
            best.clear();
            bool white = true;
            for (std::size_t i = 0; size >= 3 && i + size <= all.size(); i += size) {
                best.insert(best.end(), {all[i], all[i + 1], all[i + 2]});
                white = white && std::min({all[i], all[i + 1], all[i + 2]}) > 0.999f;
            }
            // When a material does not use the painted colours, Blender writes
            // plain white first and the real colours after it.
            if (!white) {
                break;
            }
        }
        return best;
    }

    bool ReadTriangles(const cgltf_primitive& part, MeshData& mesh) const {
        const cgltf_texture_view noTexture{};
        const cgltf_texture_view& view =
            part.material ? (TextureOf(part.material->pbr_metallic_roughness.base_color_texture) ==
                                     AssetId::None
                                 ? part.material->emissive_texture
                                 : part.material->pbr_metallic_roughness.base_color_texture)
                          : noTexture;
        const cgltf_texture_transform& change = view.transform;
        const int uvSet =
            view.has_transform && change.has_texcoord ? change.texcoord : view.texcoord;

        const auto find = [&part](cgltf_attribute_type type, int set) {
            return cgltf_find_accessor(&part, type, set);
        };
        const std::vector<float> positions =
            ReadNumbers(find(cgltf_attribute_type_position, 0), 3);
        const std::vector<float> normals = ReadNumbers(find(cgltf_attribute_type_normal, 0), 3);
        const std::vector<float> uvs = ReadNumbers(find(cgltf_attribute_type_texcoord, uvSet), 2);
        const std::vector<float> colors = ReadColors(part);
        const std::size_t count = positions.size() / 3;
        if (count == 0) {
            return false;
        }
        const auto at = [](const std::vector<float>& list, std::size_t i) {
            return Vec3{list[i * 3], list[i * 3 + 1], list[i * 3 + 2]};
        };
        mesh.vertices.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            Vertex& vertex = mesh.vertices[i];
            vertex.position = at(positions, i);
            if (normals.size() == positions.size()) {
                vertex.normal = Normalize(at(normals, i));
            }
            if (colors.size() == positions.size()) {
                vertex.color = LightToBrightness(at(colors, i));
            }
            if (uvs.size() == count * 2) {
                Vec2 uv{uvs[i * 2], uvs[i * 2 + 1]};
                if (view.has_transform) {
                    const float c = std::cos(change.rotation);
                    const float s = std::sin(change.rotation);
                    const Vec2 scaled{uv.x * change.scale[0], uv.y * change.scale[1]};
                    uv = {scaled.x * c + scaled.y * s + change.offset[0],
                          scaled.y * c - scaled.x * s + change.offset[1]};
                }
                vertex.uv = uv;
            }
        }

        const std::size_t indexCount = part.indices ? part.indices->count : count;
        for (std::size_t i = 0; i < indexCount / 3 * 3; ++i) {
            const std::size_t index = part.indices ? cgltf_accessor_read_index(part.indices, i) : i;
            if (index >= count) {
                return false;
            }
            mesh.indices.push_back(static_cast<std::uint32_t>(index));
        }
        mesh.joints = ReadJoints(part, count);
        if (normals.size() != positions.size()) {
            MakeFlat(mesh);
        }
        return true;
    }

    void ReadNode(const cgltf_node& node, int parent, GltfSkeleton& skeleton) {
        skeleton.AddBone(node);
        int index = -1;
        if (skeleton.Moves(node)) {
            if (node.mesh) {
                moving_.push_back({file_.objects.size(), &node});
                file_.objects.push_back({.name = NameOf(node), .moves = true});
            }
        } else if (!skeleton.OnlyHoldsBones(node)) {
            float numbers[16];
            if (parent < 0) { // what it is attached to is not an object here
                cgltf_node_transform_world(&node, numbers);
            } else {
                cgltf_node_transform_local(&node, numbers);
            }
            index = static_cast<int>(file_.objects.size());
            file_.objects.push_back({
                .name = NameOf(node),
                .parent = parent,
                .transform = ToTransform(ToMatrix(numbers)),
                .mesh = node.mesh ? static_cast<int>(node.mesh - data_.meshes) : -1,
            });
        }
        for (cgltf_size i = 0; i < node.children_count; ++i) {
            ReadNode(*node.children[i], index, skeleton);
        }
    }

    std::string NameOf(const cgltf_node& node) const {
        return TextOr(node.name, "Object " + std::to_string(file_.objects.size() + 1));
    }

    void ConnectWithBones(GltfSkeleton& skeleton) {
        for (const auto& [object, node] : moving_) {
            file_.objects[object].mesh = skeleton.Bind(*node);
        }
        // Every moving object may have got its own copy. If no other one needs the
        // original, that is not worth keeping. All others stand still.
        std::vector<bool> shown(file_.model.meshes.size());
        std::vector<bool> bends(file_.model.meshes.size());
        for (const ImportedObject& object : file_.objects) {
            if (object.mesh >= 0) {
                shown[static_cast<std::size_t>(object.mesh)] = true;
                bends[static_cast<std::size_t>(object.mesh)] = object.moves;
            }
        }
        for (const auto& [object, node] : moving_) {
            const auto original = static_cast<std::size_t>(node->mesh - data_.meshes);
            if (!shown[original]) {
                file_.model.meshes[original].parts.clear();
            }
        }
        for (std::size_t i = 0; i < bends.size(); ++i) {
            for (MeshPart& part : file_.model.meshes[i].parts) {
                if (!bends[i]) {
                    part.data.joints.clear();
                }
            }
        }
    }

    // An object that follows bones, and the node that it came from.
    struct MovingObject {
        std::size_t object;
        const cgltf_node* node;
    };

    std::vector<MovingObject> moving_;
    ImportedFile& file_;
    const cgltf_data& data_;
    const cgltf_options& options_;
    std::vector<AssetId> textures_; // in the order of data_.images
};

} // namespace

void ReadGltf(ImportedFile& file) {
    cgltf_options options{};
    options.file.read = ReadForCgltf;
    options.file.release = ReleaseForCgltf;
    const std::string path = GenericPathText(file.file);

    cgltf_data* loaded = nullptr;
    cgltf_result result = cgltf_parse_file(&options, path.c_str(), &loaded);
    const std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(loaded, cgltf_free);
    if (result != cgltf_result_success) {
        file.model.error = Explain(result);
        return;
    }
    if (file.model.error = UnsupportedFeature(*data); !file.model.error.empty()) {
        return;
    }
    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        const std::string uri = data->buffers[i].uri ? data->buffers[i].uri : "";
        if (!uri.empty() && !uri.starts_with("data:")) {
            std::string decoded = uri;
            decoded.resize(cgltf_decode_uri(decoded.data()));
            file.model.companions.push_back(file.file.parent_path() / PathFromText(decoded));
        }
    }
    result = cgltf_load_buffers(&options, data.get(), path.c_str());
    if (result == cgltf_result_success) {
        result = cgltf_validate(data.get()); // so that reading never leaves the file
    }
    if (result != cgltf_result_success) {
        file.model.error = Explain(result);
        return;
    }
    GltfReader(file, *data, options).Read();
}

} // namespace engine
