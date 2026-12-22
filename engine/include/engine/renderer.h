#pragma once

#include <memory>

#include "engine/api.h"
#include "engine/camera_view.h"
#include "engine/image.h"
#include "engine/mesh.h"
#include "engine/render_settings.h"
#include "engine/world.h"

namespace engine {

struct RenderStats {
    int drawn = 0;     // objects sent to the graphics card
    int skipped = 0;   // objects outside the view or beyond the fog
    int triangles = 0; // triangles in the drawn objects
};

// Draws a World in the PS1 style.
//
// The result goes to a texture, not straight to the screen. The editor shows it
// in a panel and an exported game will stretch it over the window.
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
    // that name before. SetMesh returns false if the mesh is empty or has more
    // than 65,536 vertices.
    //
    // Objects with a mesh that is not loaded are not drawn. A texture that is
    // not loaded shows up as a pink and black pattern.
    ENGINE_API bool SetMesh(AssetId id, const MeshData& data);
    ENGINE_API void SetTexture(AssetId id, ImageData image);
    ENGINE_API bool HasMesh(AssetId id) const;
    ENGINE_API bool HasTexture(AssetId id) const;

    // The display size is used only when lowResolution is off.
    ENGINE_API RenderStats Render(World& world, const CameraView& camera,
                                  const RenderSettings& settings, int displayWidth,
                                  int displayHeight);

    // The finished picture as an OpenGL texture. OpenGL stores rows from the
    // bottom up, so whoever draws it has to flip it.
    ENGINE_API unsigned int OutputTexture() const;
    ENGINE_API int OutputWidth() const;
    ENGINE_API int OutputHeight() const;

    // Copies the finished picture back, the right way up. Slow; for tests.
    ENGINE_API ImageData ReadOutput() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
