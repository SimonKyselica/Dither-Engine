#include "engine/renderer.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "raylib.h"
#include "rlgl.h"

#include "engine/animation.h"
#include "render/light_list.h"
#include "render/shaders.h"
#include "render/view_volume.h"

namespace engine {
namespace {

constexpr float kNearDistance = 0.05f;
constexpr float kFarDistance = 500.0f;
constexpr std::size_t kMaxVertices = 65536; // raylib stores indices in 16 bits

struct LoadedPart {
    Mesh mesh{};
    AssetId material = AssetId::None;
    std::vector<JointShares> joints; // of each corner; empty for a mesh without bones
    // Whether the graphics card has the corners of some pose, and not the original ones.
    mutable bool isPosed = false;
};

// All corners that follow a joint are inside this ball, which moves along with it.
struct JointBall {
    std::size_t joint = 0;
    Vec3 center;
    float radius = 0.0f;
};

struct MeshSlot {
    bool loaded = false;
    std::vector<LoadedPart> parts;
    int triangles = 0;
    Bounds bounds;
    // The smallest easy ball around the mesh, used to skip unseen objects.
    Vec3 center;
    float radius = 0.0f;
    std::vector<JointBall> balls;
    std::size_t jointCount = 0; // how many a pose must have at least
};

// Keeps the picture as it was, so the PS1 version can be made again whenever
// the texture settings change.
struct TextureSlot {
    bool loaded = false;
    ImageData source;
    Texture2D original{};
    Texture2D reduced{};
    int reducedSize = 0; // the settings that `reduced` was made with
    int reducedColors = 0;
};

struct MaterialSlot {
    bool loaded = false;
    Material material;
};

Texture2D UploadTexture(const ImageData& image) {
    const Image view = {
        // raylib only reads from this, but its struct has no const pointer.
        .data = const_cast<std::uint8_t*>(image.pixels.data()),
        .width = image.width,
        .height = image.height,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    return LoadTextureFromImage(view);
}

template <typename T>
T* AllocateArray(std::size_t count) {
    return static_cast<T*>(MemAlloc(static_cast<unsigned int>(count * sizeof(T))));
}

std::uint8_t ToByte(float value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

Color ToColor(Vec3 color, float opacity) {
    return {ToByte(color.x), ToByte(color.y), ToByte(color.z), ToByte(opacity)};
}

Matrix ToRaylib(const Matrix4& m) {
    const auto& [x, y, z] = m.axes;
    return {
        x.x, y.x, z.x, m.origin.x, //
        x.y, y.y, z.y, m.origin.y, //
        x.z, y.z, z.z, m.origin.z, //
        0.0f, 0.0f, 0.0f, 1.0f,
    };
}

// Bright and ugly on purpose, so a missing texture is easy to notice.
ImageData MissingTexture() {
    ImageData image(2, 2);
    image.pixels = {255, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255};
    return image;
}

// Returns the slot for an asset, making the list longer if needed.
template <typename Slot>
Slot& SlotFor(std::vector<Slot>& slots, AssetId id) {
    const auto index = static_cast<std::size_t>(id);
    if (index >= slots.size()) {
        slots.resize(index + 1);
    }
    return slots[index];
}

// Returns nullptr when nothing is loaded for the asset.
template <typename Slot>
Slot* FindSlot(std::vector<Slot>& slots, AssetId id) {
    const auto index = static_cast<std::size_t>(id);
    return index < slots.size() && slots[index].loaded ? &slots[index] : nullptr;
}

bool IsMirrored(const Matrix4& matrix) {
    return Dot(matrix.axes[0], Cross(matrix.axes[1], matrix.axes[2])) < 0.0f;
}

bool IsSeeThrough(const Material& material) {
    return material.blend == Material::Blend::Glass || material.blend == Material::Blend::Glow;
}

// Makes sure the texture has this size, creating it again only when needed.
void ResizeTarget(RenderTexture2D& target, int width, int height) {
    if (target.id != 0 && target.texture.width == width && target.texture.height == height) {
        return;
    }
    if (target.id != 0) {
        UnloadRenderTexture(target);
    }
    target = LoadRenderTexture(width, height);
}

Vec3 VertexAt(const Mesh& mesh, std::size_t index) {
    const float* p = &mesh.vertices[index * 3];
    return {p[0], p[1], p[2]};
}

// How the bones move the corners of an entity's mesh right now. Returns nullptr if
// nothing does.
const std::vector<Matrix4>* PoseOf(World& world, Entity entity, const MeshSlot& slot) {
    if (slot.jointCount == 0) {
        return nullptr;
    }
    const Animator* animator = AnimatorAbove(world, entity);
    // A model that was just exported again can have more bones than the pose.
    return animator && animator->state.joints.size() >= slot.jointCount ? &animator->state.joints
                                                                        : nullptr;
}

// Where the corners are, in a pose or, for nullptr, without one. The PS1 worked this out
// on its processor too, and with so few corners that is quick.
std::vector<Vec3> CornersIn(const std::vector<Matrix4>* pose, const LoadedPart& part) {
    std::vector<Vec3> corners(static_cast<std::size_t>(part.mesh.vertexCount));
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Vec3 corner = VertexAt(part.mesh, i);
        if (!pose) {
            corners[i] = corner;
            continue;
        }
        const JointShares& joints = part.joints[i];
        for (std::size_t n = 0; n < 4; ++n) {
            if (joints.shares[n] > 0.0f) {
                corners[i] += (*pose)[joints.joints[n]].Point(corner) * joints.shares[n];
            }
        }
    }
    return corners;
}

std::vector<Vec3> NormalsIn(const std::vector<Matrix4>& pose, const LoadedPart& part) {
    std::vector<Vec3> normals(static_cast<std::size_t>(part.mesh.vertexCount));
    for (std::size_t i = 0; i < normals.size(); ++i) {
        const float* p = &part.mesh.normals[i * 3];
        const Vec3 normal{p[0], p[1], p[2]};
        const JointShares& joints = part.joints[i];
        for (std::size_t n = 0; n < 4; ++n) {
            if (joints.shares[n] > 0.0f) {
                normals[i] += pose[joints.joints[n]].Direction(normal) * joints.shares[n];
            }
        }
        normals[i] = Normalize(normals[i]);
    }
    return normals;
}

// Sends the corners of a pose to the graphics card, or the original ones for nullptr.
void SendPose(const std::vector<Matrix4>* pose, const LoadedPart& part) {
    if (!pose && !part.isPosed) {
        return;
    }
    constexpr int kPositions = 0; // the numbers that raylib gives to these lists
    constexpr int kNormals = 2;
    const int size = part.mesh.vertexCount * static_cast<int>(sizeof(Vec3));
    if (pose) {
        UpdateMeshBuffer(part.mesh, kPositions, CornersIn(pose, part).data(), size, 0);
        UpdateMeshBuffer(part.mesh, kNormals, NormalsIn(*pose, part).data(), size, 0);
    } else {
        UpdateMeshBuffer(part.mesh, kPositions, part.mesh.vertices, size, 0);
        UpdateMeshBuffer(part.mesh, kNormals, part.mesh.normals, size, 0);
    }
    part.isPosed = pose != nullptr;
}

float LargestScale(const Matrix4& matrix) {
    return std::max({Length(matrix.axes[0]), Length(matrix.axes[1]), Length(matrix.axes[2])});
}

void Include(std::optional<Bounds>& bounds, Vec3 low, Vec3 high) {
    if (!bounds) {
        bounds = Bounds{low, high};
        return;
    }
    Vec3& a = bounds->low;
    Vec3& b = bounds->high;
    a = {std::min(a.x, low.x), std::min(a.y, low.y), std::min(a.z, low.z)};
    b = {std::max(b.x, high.x), std::max(b.y, high.y), std::max(b.z, high.z)};
}

// Finds the balls. A corner that follows several joints always stays between them.
void MeasureJoints(MeshSlot& slot) {
    std::map<std::size_t, std::optional<Bounds>> boxes;
    const auto forEach = [&slot](auto function) {
        for (const LoadedPart& part : slot.parts) {
            for (std::size_t i = 0; i < part.joints.size(); ++i) {
                for (std::size_t n = 0; n < 4; ++n) {
                    if (part.joints[i].shares[n] > 0.0f) {
                        function(std::size_t{part.joints[i].joints[n]}, VertexAt(part.mesh, i));
                    }
                }
            }
        }
    };
    forEach([&](std::size_t joint, Vec3 corner) { Include(boxes[joint], corner, corner); });
    std::map<std::size_t, JointBall> balls;
    for (const auto& [joint, box] : boxes) {
        balls[joint] = {joint, (box->low + box->high) * 0.5f, 0.0f};
        slot.jointCount = std::max(slot.jointCount, joint + 1);
    }
    forEach([&](std::size_t joint, Vec3 corner) {
        JointBall& ball = balls[joint];
        ball.radius = std::max(ball.radius, Length(corner - ball.center));
    });
    for (const auto& [joint, ball] : balls) {
        slot.balls.push_back(ball);
    }
}

// A ball around the whole mesh in this pose. Working out all corners takes much longer.
JointBall BallAround(const MeshSlot& slot, const std::vector<Matrix4>* pose) {
    if (!pose) {
        return {0, slot.center, slot.radius};
    }
    std::vector<JointBall> moved;
    std::optional<Bounds> box;
    for (const JointBall& ball : slot.balls) {
        const Matrix4& joint = (*pose)[ball.joint];
        const float radius = ball.radius * LargestScale(joint);
        moved.push_back({ball.joint, joint.Point(ball.center), radius});
        const Vec3 around{radius, radius, radius};
        Include(box, moved.back().center - around, moved.back().center + around);
    }
    JointBall whole{0, (box->low + box->high) * 0.5f, 0.0f};
    for (const JointBall& ball : moved) {
        whole.radius = std::max(whole.radius, Length(ball.center - whole.center) + ball.radius);
    }
    return whole;
}

// Where a line starting at `origin` hits the mesh: 1 = at origin + direction.
// Returns a negative number if it misses. The corners are those of the mesh.
float HitMesh(const Mesh& mesh, const std::vector<Vec3>& corners, Vec3 origin, Vec3 direction,
              bool twoSided) {
    const auto corner = [&](int index) { return corners[mesh.indices[index]]; };
    float nearest = -1.0f;
    for (int i = 0; i < mesh.triangleCount * 3; i += 3) {
        const Vec3 a = corner(i);
        const Vec3 side1 = corner(i + 1) - a;
        const Vec3 side2 = corner(i + 2) - a;
        const Vec3 cross = Cross(direction, side2);
        const float facing = Dot(side1, cross);
        // Ignore triangles seen from behind, because they are not drawn either.
        if (facing < 1e-12f && (!twoSided || facing > -1e-12f)) {
            continue;
        }
        const Vec3 offset = origin - a;
        const float u = Dot(offset, cross) / facing;
        const Vec3 cross2 = Cross(offset, side1);
        const float v = Dot(direction, cross2) / facing;
        const float distance = Dot(side2, cross2) / facing;
        if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && distance > 0.0f &&
            (nearest < 0.0f || distance < nearest)) {
            nearest = distance;
        }
    }
    return nearest;
}

Mesh UploadPart(const MeshData& data) {
    const std::size_t vertexCount = data.vertices.size();
    Mesh mesh{};
    mesh.vertexCount = static_cast<int>(vertexCount);
    mesh.triangleCount = static_cast<int>(data.indices.size() / 3);
    mesh.vertices = AllocateArray<float>(vertexCount * 3);
    mesh.normals = AllocateArray<float>(vertexCount * 3);
    mesh.texcoords = AllocateArray<float>(vertexCount * 2);
    mesh.colors = AllocateArray<unsigned char>(vertexCount * 4);
    mesh.indices = AllocateArray<unsigned short>(data.indices.size());
    for (std::size_t i = 0; i < vertexCount; ++i) {
        const Vertex& vertex = data.vertices[i];
        const Color color = ToColor(vertex.color, 1.0f);
        std::memcpy(&mesh.vertices[i * 3], &vertex.position, sizeof(Vec3));
        std::memcpy(&mesh.normals[i * 3], &vertex.normal, sizeof(Vec3));
        std::memcpy(&mesh.texcoords[i * 2], &vertex.uv, sizeof(Vec2));
        std::memcpy(&mesh.colors[i * 4], &color, sizeof(Color));
    }
    for (std::size_t i = 0; i < data.indices.size(); ++i) {
        mesh.indices[i] = static_cast<unsigned short>(data.indices[i]);
    }
    UploadMesh(&mesh, !data.joints.empty()); // true means that it will change often
    return mesh;
}

void Unload(MeshSlot& slot) {
    for (const LoadedPart& part : slot.parts) {
        UnloadMesh(part.mesh);
    }
    slot = {};
}

void Unload(TextureSlot& slot) {
    UnloadTexture(slot.original); // does nothing for an empty slot
    UnloadTexture(slot.reduced);
    slot = {};
}

// One part of an object, ready to be drawn.
struct DrawItem {
    const LoadedPart* part = nullptr;
    const std::vector<Matrix4>* pose = nullptr;
    Material material;
    Vec3 tint; // of the object
    bool lit = true;
    Matrix4 placement;
    Vec3 center; // of the whole object in the world
    float radius = 0.0f;
    float distance = 0.0f; // from the camera
};

float FarthestVisible(const World& world, const RenderSettings& settings) {
    return settings.fog ? std::min(world.environment.fogEnd, kFarDistance) : kFarDistance;
}

} // namespace

struct Picture::Impl {
    RenderTexture2D scene{};  // before colour reduction
    RenderTexture2D output{}; // finished
};

struct Renderer::Impl {
    // The position in these lists is the number behind the AssetId.
    std::vector<MeshSlot> meshes;
    std::vector<TextureSlot> textures;
    std::vector<MaterialSlot> materials;
    Texture2D missingTexture{};
    std::function<void(AssetId)> loader;

    ::Material material{}; // raylib's kind of material; holds the scene shader
    Shader colorShader{};

    struct {
        int snapGrid, warp, fogRange, fogColor, cutout;
        int useLighting, normalSign, ambientColor, lightCount, lightPositions, lightColors;
        int reduceColors, useDithering;
    } uniform{};

    void SetFloat(int location, float value) {
        SetShaderValue(material.shader, location, &value, SHADER_UNIFORM_FLOAT);
    }
    void SetInt(int location, int value) {
        SetShaderValue(material.shader, location, &value, SHADER_UNIFORM_INT);
    }
    void SetVec2(int location, Vec2 value) {
        SetShaderValue(material.shader, location, &value, SHADER_UNIFORM_VEC2);
    }
    void SetVec3(int location, Vec3 value) {
        SetShaderValue(material.shader, location, &value, SHADER_UNIFORM_VEC3);
    }

    // The material that is really used, given the choice of the object and the
    // one that comes with the mesh.
    Material MaterialFor(AssetId chosen, AssetId own);
    Texture2D TextureFor(AssetId id, const RenderSettings& settings);
    void LoadWhatIsNeeded(World& world);
    void Draw(const DrawItem& item, const std::vector<ActiveLight>& lights,
              const RenderSettings& settings, const Environment& environment);
    void SendLights(const std::vector<ActiveLight>& lights);
    RenderStats DrawScene(World& world, const CameraView& camera, const RenderSettings& settings,
                          const RenderTexture2D& target);
    void ReduceColors(const RenderSettings& settings, const RenderTexture2D& from,
                      const RenderTexture2D& to);
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {
    Impl& r = *impl_;
    r.material = LoadMaterialDefault();
    r.material.shader = LoadShaderFromMemory(kSceneVertexShader, kSceneFragmentShader);
    r.colorShader = LoadShaderFromMemory(nullptr, kColorFragmentShader);
    r.missingTexture = UploadTexture(MissingTexture());

    const auto find = [&](const char* name) { return GetShaderLocation(r.material.shader, name); };
    r.uniform.snapGrid = find("snapGrid");
    r.uniform.warp = find("warp");
    r.uniform.fogRange = find("fogRange");
    r.uniform.fogColor = find("fogColor");
    r.uniform.cutout = find("cutout");
    r.uniform.useLighting = find("useLighting");
    r.uniform.normalSign = find("normalSign");
    r.uniform.ambientColor = find("ambientColor");
    r.uniform.lightCount = find("lightCount");
    r.uniform.lightPositions = find("lightPositions");
    r.uniform.lightColors = find("lightColors");
    r.uniform.reduceColors = GetShaderLocation(r.colorShader, "reduceColors");
    r.uniform.useDithering = GetShaderLocation(r.colorShader, "useDithering");
}

Renderer::~Renderer() {
    Impl& r = *impl_;
    for (MeshSlot& slot : r.meshes) {
        Unload(slot);
    }
    for (TextureSlot& slot : r.textures) {
        Unload(slot);
    }
    UnloadTexture(r.missingTexture);
    // UnloadMaterial also unloads the texture that was drawn last, which is
    // already gone. Texture 0 means "nothing to unload".
    r.material.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{};
    UnloadMaterial(r.material);
    UnloadShader(r.colorShader);
}

Picture::Picture() : impl_(std::make_unique<Impl>()) {}

Picture::~Picture() {
    if (impl_->scene.id != 0) {
        UnloadRenderTexture(impl_->scene);
        UnloadRenderTexture(impl_->output);
    }
}

bool Renderer::SetMesh(AssetId id, const MeshData& data) {
    return SetMesh(id, std::vector<MeshPart>{{.data = data}});
}

bool Renderer::SetMesh(AssetId id, const std::vector<MeshPart>& parts) {
    MeshSlot slot;
    for (const MeshPart& part : parts) {
        const std::size_t count = part.data.vertices.size();
        if (count > kMaxVertices) {
            TraceLog(LOG_ERROR, "Mesh \"%s\" is too detailed: %i corners, and %i is the most",
                     AssetName(id).c_str(), static_cast<int>(count),
                     static_cast<int>(kMaxVertices));
            return false;
        }
        if (count > 0 && !part.data.indices.empty()) {
            slot.loaded = true;
        }
    }
    if (id == AssetId::None || !slot.loaded) {
        TraceLog(LOG_ERROR, "Mesh \"%s\" is empty", AssetName(id).c_str());
        return false;
    }

    slot.bounds = BoundsOf(parts);
    slot.center = (slot.bounds.low + slot.bounds.high) * 0.5f;
    for (const MeshPart& part : parts) {
        if (part.data.vertices.empty() || part.data.indices.empty()) {
            continue;
        }
        for (const Vertex& vertex : part.data.vertices) {
            slot.radius = std::max(slot.radius, Length(vertex.position - slot.center));
        }
        slot.parts.push_back({UploadPart(part.data), part.material, part.data.joints});
        slot.triangles += slot.parts.back().mesh.triangleCount;
    }
    MeasureJoints(slot);
    MeshSlot& target = SlotFor(impl_->meshes, id);
    Unload(target);
    target = std::move(slot);
    return true;
}

void Renderer::SetTexture(AssetId id, ImageData image) {
    if (id == AssetId::None || image.pixels.empty()) {
        return;
    }
    TextureSlot& slot = SlotFor(impl_->textures, id);
    Unload(slot);
    slot.original = UploadTexture(image);
    slot.source = std::move(image);
    slot.loaded = true;
}

void Renderer::SetMaterial(AssetId id, const Material& material) {
    if (id != AssetId::None) {
        SlotFor(impl_->materials, id) = {true, material};
    }
}

void Renderer::RemoveMesh(AssetId id) {
    if (MeshSlot* slot = FindSlot(impl_->meshes, id)) {
        Unload(*slot);
    }
}

void Renderer::RemoveTexture(AssetId id) {
    if (TextureSlot* slot = FindSlot(impl_->textures, id)) {
        Unload(*slot);
    }
}

void Renderer::RemoveMaterial(AssetId id) {
    if (MaterialSlot* slot = FindSlot(impl_->materials, id)) {
        *slot = {};
    }
}

bool Renderer::HasMesh(AssetId id) const {
    return FindSlot(impl_->meshes, id) != nullptr;
}

bool Renderer::HasTexture(AssetId id) const {
    return FindSlot(impl_->textures, id) != nullptr;
}

const Material* Renderer::FindMaterial(AssetId id) const {
    const MaterialSlot* slot = FindSlot(impl_->materials, id);
    return slot ? &slot->material : nullptr;
}

void Renderer::SetLoader(std::function<void(AssetId)> loader) {
    impl_->loader = std::move(loader);
}

Material Renderer::MaterialOf(const MeshRenderer& object) {
    const MeshSlot* slot = FindSlot(impl_->meshes, object.mesh);
    return impl_->MaterialFor(object.material, slot ? slot->parts[0].material : AssetId::None);
}

Renderer::TextureInfo Renderer::FindTexture(AssetId id, const RenderSettings& settings) {
    const TextureSlot* slot = FindSlot(impl_->textures, id);
    if (!slot) {
        return {};
    }
    return {impl_->TextureFor(id, settings).id, slot->source.width, slot->source.height};
}

std::optional<Bounds> Renderer::MeshBounds(AssetId id) const {
    const MeshSlot* slot = FindSlot(impl_->meshes, id);
    return slot ? std::optional(slot->bounds) : std::nullopt;
}

std::optional<Bounds> Renderer::BoundsNow(World& world, Entity entity) const {
    const auto* object = world.TryGet<MeshRenderer>(entity);
    const MeshSlot* slot = object ? FindSlot(impl_->meshes, object->mesh) : nullptr;
    if (!slot) {
        return std::nullopt;
    }
    const std::vector<Matrix4>* pose = PoseOf(world, entity, *slot);
    if (!pose) {
        return slot->bounds;
    }
    std::optional<Bounds> bounds;
    for (const LoadedPart& part : slot->parts) {
        for (const Vec3 corner : CornersIn(pose, part)) {
            Include(bounds, corner, corner);
        }
    }
    return bounds;
}

std::vector<Vec3> Renderer::Triangles(AssetId id) const {
    std::vector<Vec3> corners;
    if (const MeshSlot* slot = FindSlot(impl_->meshes, id)) {
        for (const LoadedPart& part : slot->parts) {
            for (int i = 0; i < part.mesh.triangleCount * 3; ++i) {
                corners.push_back(VertexAt(part.mesh, part.mesh.indices[i]));
            }
        }
    }
    return corners;
}

Material Renderer::Impl::MaterialFor(AssetId chosen, AssetId own) {
    const AssetId id = chosen != AssetId::None ? chosen : own;
    if (const MaterialSlot* slot = FindSlot(materials, id)) {
        return slot->material;
    }
    // A picture is a material too. If it does not exist, the pattern for missing
    // textures appears.
    return {.texture = id};
}

Texture2D Renderer::Impl::TextureFor(AssetId id, const RenderSettings& settings) {
    if (id == AssetId::None) {
        // raylib's own plain white texture, so only the tint is visible.
        return {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    }
    TextureSlot* slot = FindSlot(textures, id);
    if (!slot) {
        return missingTexture;
    }
    if (!settings.smallTextures) {
        return slot->original;
    }
    if (slot->reducedSize != settings.textureSize ||
        slot->reducedColors != settings.textureColors) {
        UnloadTexture(slot->reduced);
        slot->reduced = UploadTexture(engine::ReduceColors(
            ShrinkImage(slot->source, settings.textureSize), settings.textureColors));
        slot->reducedSize = settings.textureSize;
        slot->reducedColors = settings.textureColors;
    }
    return slot->reduced;
}

void Renderer::Impl::LoadWhatIsNeeded(World& world) {
    if (!loader) {
        return;
    }
    const auto loadMaterial = [this](AssetId id) {
        if (id == AssetId::None) {
            return;
        }
        if (!FindSlot(materials, id) && !FindSlot(textures, id)) {
            loader(id);
        }
        const AssetId texture = MaterialFor(id, AssetId::None).texture;
        if (texture != id && texture != AssetId::None && !FindSlot(textures, texture)) {
            loader(texture);
        }
    };
    for (auto [entity, object] : world.View<MeshRenderer>().each()) {
        if (object.mesh != AssetId::None && !FindSlot(meshes, object.mesh)) {
            loader(object.mesh);
        }
        loadMaterial(object.material);
        if (object.material == AssetId::None) {
            // Loading a texture never changes the list of meshes.
            if (const MeshSlot* slot = FindSlot(meshes, object.mesh)) {
                for (const LoadedPart& part : slot->parts) {
                    loadMaterial(part.material);
                }
            }
        }
    }
}

void Renderer::Impl::SendLights(const std::vector<ActiveLight>& lights) {
    std::array<Vector4, kMaxLightsPerObject> positions{};
    std::array<Vector4, kMaxLightsPerObject> colors{};
    for (std::size_t i = 0; i < lights.size(); ++i) {
        const ActiveLight& light = lights[i];
        positions[i] = {light.position.x, light.position.y, light.position.z,
                        light.directional ? 0.0f : 1.0f};
        colors[i] = {light.color.x, light.color.y, light.color.z, std::max(light.range, 0.001f)};
    }
    const int count = static_cast<int>(lights.size());
    SetInt(uniform.lightCount, count);
    if (count > 0) {
        SetShaderValueV(material.shader, uniform.lightPositions, positions.data(),
                        SHADER_UNIFORM_VEC4, count);
        SetShaderValueV(material.shader, uniform.lightColors, colors.data(), SHADER_UNIFORM_VEC4,
                        count);
    }
}

RenderStats Renderer::Impl::DrawScene(World& world, const CameraView& view,
                                      const RenderSettings& settings,
                                      const RenderTexture2D& target) {
    const Vec3 lookAt = view.position + view.Forward();
    const Vec3 up = view.Up();
    const Camera3D camera = {
        .position = {view.position.x, view.position.y, view.position.z},
        .target = {lookAt.x, lookAt.y, lookAt.z},
        .up = {up.x, up.y, up.z},
        .fovy = view.fieldOfView,
        .projection = CAMERA_PERSPECTIVE,
    };

    // The snapping grid always follows the low resolution, so the wobble also
    // stays visible in a full-size picture.
    const float step = std::max(settings.snapStep, 0.01f);
    const Vec2 snapGrid = {static_cast<float>(settings.width) * 0.5f / step,
                           static_cast<float>(settings.height) * 0.5f / step};
    SetVec2(uniform.snapGrid, settings.vertexSnapping ? snapGrid : Vec2{});
    SetFloat(uniform.warp, settings.textureWarping ? settings.warpAmount : 0.0f);
    const Environment& environment = world.environment;
    SetVec2(uniform.fogRange,
            settings.fog ? Vec2{environment.fogStart, environment.fogEnd} : Vec2{});
    SetVec3(uniform.ambientColor, environment.ambientColor);

    std::vector<ActiveLight> lights;
    for (auto [entity, light] : world.View<Light>().each()) {
        const Matrix4 matrix = world.WorldMatrix(entity);
        const bool directional = light.type == Light::Type::Directional;
        lights.push_back({
            .directional = directional,
            // A directional light shines along its own -Z direction, so +Z
            // points towards it.
            .position = directional ? Normalize(matrix.axes[2]) : matrix.origin,
            .color = light.color * light.intensity,
            .range = light.range,
        });
    }

    const float aspect =
        static_cast<float>(target.texture.width) / static_cast<float>(target.texture.height);
    const ViewVolume visible(view, aspect, kNearDistance, FarthestVisible(world, settings));

    RenderStats stats;
    std::vector<DrawItem> solid;
    std::vector<DrawItem> seeThrough;
    for (auto [entity, object] : world.View<MeshRenderer>().each()) {
        const MeshSlot* slot = FindSlot(meshes, object.mesh);
        if (!slot) {
            continue;
        }
        DrawItem item{
            .tint = object.tint,
            .lit = settings.lighting && object.lit,
            .placement = world.WorldMatrix(entity),
        };
        item.pose = PoseOf(world, entity, *slot);
        const JointBall ball = BallAround(*slot, item.pose);
        item.center = item.placement.Point(ball.center);
        item.radius = ball.radius * LargestScale(item.placement);
        if (!visible.Touches(item.center, item.radius)) {
            ++stats.skipped;
            continue;
        }
        ++stats.drawn;
        stats.triangles += slot->triangles;
        item.distance = Length(item.center - view.position);
        for (const LoadedPart& part : slot->parts) {
            item.part = &part;
            item.material = MaterialFor(object.material, part.material);
            (IsSeeThrough(item.material) ? seeThrough : solid).push_back(item);
        }
    }
    // Glass must be drawn last, and the farthest first, because it is mixed with
    // whatever is already in the picture.
    std::stable_sort(seeThrough.begin(), seeThrough.end(), [](const auto& a, const auto& b) {
        return a.distance > b.distance;
    });

    BeginTextureMode(target);
    ClearBackground(ToColor(environment.skyColor, 1.0f));
    rlSetClipPlanes(kNearDistance, kFarDistance);
    BeginMode3D(camera);
    for (const DrawItem& item : solid) {
        Draw(item, lights, settings, environment);
    }
    rlDisableDepthMask(); // glass does not hide other glass
    for (const DrawItem& item : seeThrough) {
        Draw(item, lights, settings, environment);
    }
    rlEnableDepthMask();
    rlSetBlendMode(RL_BLEND_ALPHA);
    rlSetCullFace(RL_CULL_FACE_BACK);
    EndMode3D();
    EndTextureMode();
    return stats;
}

void Renderer::Impl::Draw(const DrawItem& item, const std::vector<ActiveLight>& lights,
                          const RenderSettings& settings, const Environment& environment) {
    const Material& look = item.material;
    const bool glows = look.blend == Material::Blend::Glow;
    const bool lit = item.lit && look.lit;
    SetInt(uniform.useLighting, lit ? 1 : 0);
    if (lit) {
        SendLights(PickLights(lights, item.center, item.radius));
    }
    SetInt(uniform.cutout, look.blend == Material::Blend::Solid ? 0 : 1);
    // Something that only adds light fades to nothing in the fog.
    SetVec3(uniform.fogColor, glows ? Vec3{} : environment.skyColor);
    rlSetBlendMode(glows ? RL_BLEND_ADDITIVE : RL_BLEND_ALPHA);

    MaterialMap& map = material.maps[MATERIAL_MAP_DIFFUSE];
    const Vec3 tint{look.tint.x * item.tint.x, look.tint.y * item.tint.y, look.tint.z * item.tint.z};
    map.color = ToColor(tint, IsSeeThrough(look) ? look.opacity : 1.0f);
    map.texture = TextureFor(look.texture, settings);

    SendPose(item.pose, *item.part);
    // The graphics card tells front from back by the order of the corners, and
    // mirroring an object turns that around.
    const bool mirrored = IsMirrored(item.placement);
    const auto drawSide = [&](bool front) {
        SetFloat(uniform.normalSign, front ? 1.0f : -1.0f);
        rlSetCullFace(front != mirrored ? RL_CULL_FACE_BACK : RL_CULL_FACE_FRONT);
        DrawMesh(item.part->mesh, material, ToRaylib(item.placement));
    };
    if (look.twoSided) {
        drawSide(false); // first, so that glass shows its far side behind the near one
    }
    drawSide(true);
}

void Renderer::Impl::ReduceColors(const RenderSettings& settings, const RenderTexture2D& from,
                                  const RenderTexture2D& to) {
    const int reduce = settings.colorReduction ? 1 : 0;
    const int dither = settings.dithering ? 1 : 0;
    SetShaderValue(colorShader, uniform.reduceColors, &reduce, SHADER_UNIFORM_INT);
    SetShaderValue(colorShader, uniform.useDithering, &dither, SHADER_UNIFORM_INT);

    const auto width = static_cast<float>(from.texture.width);
    const auto height = static_cast<float>(from.texture.height);
    BeginTextureMode(to);
    BeginShaderMode(colorShader);
    // The negative height undoes raylib's flip, so both textures match.
    DrawTextureRec(from.texture, {0.0f, 0.0f, width, -height}, {0.0f, 0.0f}, WHITE);
    EndShaderMode();
    EndTextureMode();
}

RenderStats Renderer::Render(World& world, const CameraView& camera, const RenderSettings& settings,
                             int displayWidth, int displayHeight, Picture& picture) {
    const int width = std::max(1, settings.lowResolution ? settings.width : displayWidth);
    const int height = std::max(1, settings.lowResolution ? settings.height : displayHeight);
    Picture::Impl& target = *picture.impl_;
    ResizeTarget(target.scene, width, height);
    ResizeTarget(target.output, width, height);
    impl_->LoadWhatIsNeeded(world);

    const RenderStats stats = impl_->DrawScene(world, camera, settings, target.scene);
    impl_->ReduceColors(settings, target.scene, target.output);
    return stats;
}

PickedObject Renderer::Pick(World& world, const CameraView& camera, const RenderSettings& settings,
                            Vec2 point, float aspect) const {
    const Vec3 origin = camera.position;
    const Vec3 direction = camera.DirectionThrough(point, aspect);
    // The direction reaches one unit forwards, so distances along it are the
    // same as depths in the picture.
    float nearest = FarthestVisible(world, settings);
    PickedObject picked;
    for (auto [entity, object] : world.View<MeshRenderer>().each()) {
        const MeshSlot* slot = FindSlot(impl_->meshes, object.mesh);
        if (!slot) {
            continue;
        }
        // Moving the line into the mesh's own space is cheaper than moving every
        // corner of the mesh out of it.
        const Matrix4 matrix = world.WorldMatrix(entity);
        const auto inverse = Inverse(matrix);
        if (!inverse) {
            continue;
        }
        const std::vector<Matrix4>* pose = PoseOf(world, entity, *slot);
        for (const LoadedPart& part : slot->parts) {
            const float distance =
                HitMesh(part.mesh, CornersIn(pose, part), inverse->Point(origin),
                        inverse->Direction(direction),
                        impl_->MaterialFor(object.material, part.material).twoSided);
            if (distance > kNearDistance && distance < nearest) {
                nearest = distance;
                picked = {entity, origin + direction * distance};
            }
        }
    }
    return picked;
}

unsigned int Picture::Texture() const {
    return impl_->output.texture.id;
}

int Picture::Width() const {
    return impl_->output.texture.width;
}

int Picture::Height() const {
    return impl_->output.texture.height;
}

ImageData Picture::Read() const {
    const Image image = LoadImageFromTexture(impl_->output.texture);
    ImageData result(image.width, image.height);
    const std::size_t rowSize = static_cast<std::size_t>(image.width) * 4;
    const auto* rows = static_cast<const std::uint8_t*>(image.data);
    for (int y = 0; y < image.height; ++y) {
        std::memcpy(result.At(0, image.height - 1 - y), rows + static_cast<std::size_t>(y) * rowSize,
                    rowSize);
    }
    UnloadImage(image);
    return result;
}

} // namespace engine
