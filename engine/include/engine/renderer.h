#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "engine/api.h"
#include "engine/camera_view.h"
#include "engine/image.h"
#include "engine/material.h"
#include "engine/mesh.h"
#include "engine/render_settings.h"
#include "engine/world.h"

namespace engine {

struct RenderStats {
    int drawn = 0;     // objects sent to the graphics card
    int skipped = 0;   // objects outside the view or beyond the fog
    int triangles = 0; // triangles in the drawn objects
};

// A finished picture on the graphics card. The editor has one for each panel that
// shows the world, and an exported game will stretch one over its window.
class Picture {
public:
    ENGINE_API Picture();
    ENGINE_API ~Picture();
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;

    // The picture as an OpenGL texture, or 0 before the first Render. OpenGL
    // stores rows from the bottom up, so whoever draws it has to flip it.
    ENGINE_API unsigned int Texture() const;
    ENGINE_API int Width() const;
    ENGINE_API int Height() const;

    // Copies the picture back, the right way up. Slow; for tests.
    ENGINE_API ImageData Read() const;

private:
    friend class Renderer;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Something found by Renderer::Pick.
struct PickedObject {
    Entity entity = kNoEntity; // kNoEntity when there was nothing
    Vec3 position;             // the point on its surface
};

// Draws a World in the PS1 style.
//
// No raylib type appears in this header. Only the engine's render folder knows
// about raylib, so it could be replaced without changing the editor or games.
class Renderer {
public:
    // A window must be open for as long as the renderer exists.
    ENGINE_API Renderer();
    ENGINE_API ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Copies data to the graphics card under the given name, replacing what had
    // that name before. SetMesh returns false if there is nothing to draw, or if
    // one part has more than 65,536 vertices.
    //
    // Objects with a mesh that is not loaded are not drawn. A texture that is
    // not loaded shows up as a pink and black pattern.
    ENGINE_API bool SetMesh(AssetId id, const std::vector<MeshPart>& parts);
    ENGINE_API bool SetMesh(AssetId id, const MeshData& data);
    ENGINE_API void SetTexture(AssetId id, ImageData image);
    ENGINE_API void SetMaterial(AssetId id, const Material& material);
    ENGINE_API void RemoveMesh(AssetId id);
    ENGINE_API void RemoveTexture(AssetId id);
    ENGINE_API void RemoveMaterial(AssetId id);
    ENGINE_API bool HasMesh(AssetId id) const;
    ENGINE_API bool HasTexture(AssetId id) const;
    // Returns nullptr when it is not loaded.
    ENGINE_API const Material* FindMaterial(AssetId id) const;

    // Called before drawing for everything the world uses that is not loaded. It
    // is called again every frame until the asset exists.
    ENGINE_API void SetLoader(std::function<void(AssetId)> loader);

    // The material an object is drawn with, whether it was chosen or comes with the
    // mesh. For a mesh with several parts, this is the one of the first part.
    ENGINE_API Material MaterialOf(const MeshRenderer& object);

    // A loaded picture as an OpenGL texture, the way objects show it with these
    // settings. The size is that of the file. Everything is 0 if it is not loaded.
    struct TextureInfo {
        unsigned int handle = 0;
        int width = 0;
        int height = 0;
    };
    ENGINE_API TextureInfo FindTexture(AssetId id, const RenderSettings& settings);

    // Returns nothing for a mesh that is not loaded.
    ENGINE_API std::optional<Bounds> MeshBounds(AssetId id) const;

    // The same for the mesh of an entity, in the pose that its Animator gives it now.
    // Returns nothing if the entity has no mesh.
    ENGINE_API std::optional<Bounds> BoundsNow(World& world, Entity entity) const;

    // The three corners of every triangle, one after the other. Empty for a mesh that
    // is not loaded. Physics uses this.
    ENGINE_API std::vector<Vec3> Triangles(AssetId id) const;

    // The display size is used only when lowResolution is off.
    ENGINE_API RenderStats Render(World& world, const CameraView& camera,
                                  const RenderSettings& settings, int displayWidth,
                                  int displayHeight, Picture& picture);

    // Finds the nearest object at a point of the picture. (0, 0) is the top left
    // corner and (1, 1) the bottom right one. The aspect is width / height.
    ENGINE_API PickedObject Pick(World& world, const CameraView& camera,
                                 const RenderSettings& settings, Vec2 point, float aspect) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
