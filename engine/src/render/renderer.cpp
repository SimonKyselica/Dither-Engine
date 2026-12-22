#include "engine/renderer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>
#include <vector>

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include "render/light_list.h"
#include "render/shaders.h"
#include "render/view_volume.h"

namespace engine {
namespace {

constexpr float kNearDistance = 0.05f;
constexpr float kFarDistance = 500.0f;
constexpr std::size_t kMaxVertices = 65536; // raylib stores indices in 16 bits

struct MeshSlot {
    Mesh mesh{};
    // The smallest easy ball around the mesh, used to skip unseen objects.
    Vec3 center;
    float radius = 0.0f;
};

// Keeps the picture as it was, so the PS1 version can be made again whenever
// the texture settings change.
struct TextureSlot {
    ImageData source;
    Texture2D original{};
    Texture2D reduced{};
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

Color ToColor(Vec3 color) {
    return {ToByte(color.x), ToByte(color.y), ToByte(color.z), 255};
}

// Scale first, then rotate (Z, X, Y), then move.
Matrix ToMatrix(const engine::Transform& transform) {
    const Vec3& p = transform.position;
    const Vec3 r = transform.rotation * kDegreesToRadians;
    const Vec3& s = transform.scale;
    Matrix matrix = MatrixScale(s.x, s.y, s.z);
    matrix = MatrixMultiply(matrix, MatrixRotateZ(r.z));
    matrix = MatrixMultiply(matrix, MatrixRotateX(r.x));
    matrix = MatrixMultiply(matrix, MatrixRotateY(r.y));
    return MatrixMultiply(matrix, MatrixTranslate(p.x, p.y, p.z));
}

Vec3 TransformPoint(Vec3 point, const Matrix& matrix) {
    const Vector3 result = Vector3Transform({point.x, point.y, point.z}, matrix);
    return {result.x, result.y, result.z};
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

} // namespace

struct Renderer::Impl {
    // Slot 0 is never used, because ID 0 means "none".
    std::vector<MeshSlot> meshes{1};
    std::vector<TextureSlot> textures{1};
    int reducedSize = 0;
    int reducedColors = 0;

    Material material{}; // holds the scene shader
    Shader colorShader{};
    RenderTexture2D scene{};  // the picture before colour reduction
    RenderTexture2D output{}; // the finished picture

    struct {
        int snapGrid, warp, fogRange, skyColor;
        int useLighting, ambientColor, lightCount, lightPositions, lightColors;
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

    void UpdateReducedTextures(const RenderSettings& settings);
    void SendLights(const std::vector<ActiveLight>& lights);
    RenderStats DrawScene(World& world, const CameraView& camera, const RenderSettings& settings);
    void ReduceOutputColors(const RenderSettings& settings);
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {
    Impl& r = *impl_;
    r.material = LoadMaterialDefault();
    r.material.shader = LoadShaderFromMemory(kSceneVertexShader, kSceneFragmentShader);
    r.colorShader = LoadShaderFromMemory(nullptr, kColorFragmentShader);

    const auto find = [&](const char* name) { return GetShaderLocation(r.material.shader, name); };
    r.uniform.snapGrid = find("snapGrid");
    r.uniform.warp = find("warp");
    r.uniform.fogRange = find("fogRange");
    r.uniform.skyColor = find("skyColor");
    r.uniform.useLighting = find("useLighting");
    r.uniform.ambientColor = find("ambientColor");
    r.uniform.lightCount = find("lightCount");
    r.uniform.lightPositions = find("lightPositions");
    r.uniform.lightColors = find("lightColors");
    r.uniform.reduceColors = GetShaderLocation(r.colorShader, "reduceColors");
    r.uniform.useDithering = GetShaderLocation(r.colorShader, "useDithering");
}

Renderer::~Renderer() {
    Impl& r = *impl_;
    for (std::size_t i = 1; i < r.meshes.size(); ++i) {
        UnloadMesh(r.meshes[i].mesh);
    }
    for (std::size_t i = 1; i < r.textures.size(); ++i) {
        UnloadTexture(r.textures[i].original);
        UnloadTexture(r.textures[i].reduced);
    }
    // UnloadMaterial also unloads the texture that was drawn last, which is
    // already gone. Texture 0 means "nothing to unload".
    r.material.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{};
    UnloadMaterial(r.material);
    UnloadShader(r.colorShader);
    if (r.scene.id != 0) {
        UnloadRenderTexture(r.scene);
        UnloadRenderTexture(r.output);
    }
}

MeshId Renderer::CreateMesh(const MeshData& data) {
    const std::size_t vertexCount = data.vertices.size();
    if (vertexCount == 0 || data.indices.empty() || vertexCount > kMaxVertices) {
        TraceLog(LOG_ERROR, "Cannot create a mesh with %i vertices", static_cast<int>(vertexCount));
        return MeshId::None;
    }

    MeshSlot slot;
    Mesh& mesh = slot.mesh;
    mesh.vertexCount = static_cast<int>(vertexCount);
    mesh.triangleCount = static_cast<int>(data.indices.size() / 3);
    mesh.vertices = AllocateArray<float>(vertexCount * 3);
    mesh.normals = AllocateArray<float>(vertexCount * 3);
    mesh.texcoords = AllocateArray<float>(vertexCount * 2);
    mesh.colors = AllocateArray<unsigned char>(vertexCount * 4);
    mesh.indices = AllocateArray<unsigned short>(data.indices.size());

    Vec3 low = data.vertices[0].position;
    Vec3 high = low;
    for (std::size_t i = 0; i < vertexCount; ++i) {
        const Vertex& vertex = data.vertices[i];
        const Color color = ToColor(vertex.color);
        std::memcpy(&mesh.vertices[i * 3], &vertex.position, sizeof(Vec3));
        std::memcpy(&mesh.normals[i * 3], &vertex.normal, sizeof(Vec3));
        std::memcpy(&mesh.texcoords[i * 2], &vertex.uv, sizeof(Vec2));
        std::memcpy(&mesh.colors[i * 4], &color, sizeof(Color));
        low = {std::min(low.x, vertex.position.x), std::min(low.y, vertex.position.y),
               std::min(low.z, vertex.position.z)};
        high = {std::max(high.x, vertex.position.x), std::max(high.y, vertex.position.y),
                std::max(high.z, vertex.position.z)};
    }
    for (std::size_t i = 0; i < data.indices.size(); ++i) {
        mesh.indices[i] = static_cast<unsigned short>(data.indices[i]);
    }

    slot.center = (low + high) * 0.5f;
    for (const Vertex& vertex : data.vertices) {
        slot.radius = std::max(slot.radius, Length(vertex.position - slot.center));
    }

    UploadMesh(&mesh, false);
    impl_->meshes.push_back(slot);
    return static_cast<MeshId>(impl_->meshes.size() - 1);
}

TextureId Renderer::CreateTexture(ImageData image) {
    TextureSlot slot;
    slot.original = UploadTexture(image);
    slot.source = std::move(image);
    impl_->textures.push_back(std::move(slot));
    impl_->reducedSize = 0; // Makes the next frame prepare the PS1 versions.
    return static_cast<TextureId>(impl_->textures.size() - 1);
}

void Renderer::Impl::UpdateReducedTextures(const RenderSettings& settings) {
    if (reducedSize == settings.textureSize && reducedColors == settings.textureColors) {
        return;
    }
    reducedSize = settings.textureSize;
    reducedColors = settings.textureColors;
    for (std::size_t i = 1; i < textures.size(); ++i) {
        TextureSlot& slot = textures[i];
        if (slot.reduced.id != 0) {
            UnloadTexture(slot.reduced);
        }
        slot.reduced =
            UploadTexture(ReduceColors(ShrinkImage(slot.source, reducedSize), reducedColors));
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
                                      const RenderSettings& settings) {
    const Vec3 target = view.position + view.Forward();
    const Vec3 up = view.Up();
    const Camera3D camera = {
        .position = {view.position.x, view.position.y, view.position.z},
        .target = {target.x, target.y, target.z},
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
    SetVec2(uniform.fogRange, settings.fog ? Vec2{settings.fogStart, settings.fogEnd} : Vec2{});
    SetVec3(uniform.skyColor, settings.skyColor);
    SetVec3(uniform.ambientColor, settings.ambientColor);

    std::vector<ActiveLight> lights;
    for (auto [entity, transform, light] : world.View<engine::Transform, Light>().each()) {
        ActiveLight active;
        active.directional = light.type == Light::Type::Directional;
        active.color = light.color * light.intensity;
        active.range = light.range;
        active.position = transform.position;
        if (active.directional) {
            // A directional light shines along its own -Z direction.
            engine::Transform rotation;
            rotation.rotation = transform.rotation;
            active.position = TransformPoint({0.0f, 0.0f, 1.0f}, ToMatrix(rotation));
        }
        lights.push_back(active);
    }

    const float aspect =
        static_cast<float>(scene.texture.width) / static_cast<float>(scene.texture.height);
    const ViewVolume visible(view, aspect, kNearDistance,
                             settings.fog ? std::min(settings.fogEnd, kFarDistance) : kFarDistance);

    RenderStats stats;
    BeginTextureMode(scene);
    ClearBackground(ToColor(settings.skyColor));
    rlSetClipPlanes(kNearDistance, kFarDistance);
    BeginMode3D(camera);
    for (auto [entity, transform, object] : world.View<engine::Transform, MeshRenderer>().each()) {
        const auto meshIndex = static_cast<std::size_t>(object.mesh);
        const auto textureIndex = static_cast<std::size_t>(object.texture);
        if (meshIndex == 0 || meshIndex >= meshes.size() || textureIndex >= textures.size()) {
            continue;
        }
        const MeshSlot& slot = meshes[meshIndex];
        const Matrix matrix = ToMatrix(transform);
        const Vec3 center = TransformPoint(slot.center, matrix);
        const Vec3& scale = transform.scale;
        const float radius =
            slot.radius * std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)});
        if (!visible.Touches(center, radius)) {
            ++stats.skipped;
            continue;
        }

        const bool lit = settings.lighting && object.lit;
        SetInt(uniform.useLighting, lit ? 1 : 0);
        if (lit) {
            SendLights(PickLights(lights, center, radius));
        }

        MaterialMap& map = material.maps[MATERIAL_MAP_DIFFUSE];
        map.color = ToColor(object.tint);
        if (textureIndex == 0) {
            map.texture = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        } else {
            const TextureSlot& texture = textures[textureIndex];
            map.texture = settings.smallTextures ? texture.reduced : texture.original;
        }
        DrawMesh(slot.mesh, material, matrix);
        ++stats.drawn;
        stats.triangles += slot.mesh.triangleCount;
    }
    EndMode3D();
    EndTextureMode();
    return stats;
}

void Renderer::Impl::ReduceOutputColors(const RenderSettings& settings) {
    const int reduce = settings.colorReduction ? 1 : 0;
    const int dither = settings.dithering ? 1 : 0;
    SetShaderValue(colorShader, uniform.reduceColors, &reduce, SHADER_UNIFORM_INT);
    SetShaderValue(colorShader, uniform.useDithering, &dither, SHADER_UNIFORM_INT);

    const auto width = static_cast<float>(scene.texture.width);
    const auto height = static_cast<float>(scene.texture.height);
    BeginTextureMode(output);
    BeginShaderMode(colorShader);
    // The negative height undoes raylib's flip, so both textures match.
    DrawTextureRec(scene.texture, {0.0f, 0.0f, width, -height}, {0.0f, 0.0f}, WHITE);
    EndShaderMode();
    EndTextureMode();
}

RenderStats Renderer::Render(World& world, const CameraView& camera, const RenderSettings& settings,
                             int displayWidth, int displayHeight) {
    const int width = std::max(1, settings.lowResolution ? settings.width : displayWidth);
    const int height = std::max(1, settings.lowResolution ? settings.height : displayHeight);
    ResizeTarget(impl_->scene, width, height);
    ResizeTarget(impl_->output, width, height);
    if (settings.smallTextures) {
        impl_->UpdateReducedTextures(settings);
    }

    const RenderStats stats = impl_->DrawScene(world, camera, settings);
    impl_->ReduceOutputColors(settings);
    return stats;
}

unsigned int Renderer::OutputTexture() const {
    return impl_->output.texture.id;
}

int Renderer::OutputWidth() const {
    return impl_->output.texture.width;
}

int Renderer::OutputHeight() const {
    return impl_->output.texture.height;
}

ImageData Renderer::ReadOutput() const {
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
