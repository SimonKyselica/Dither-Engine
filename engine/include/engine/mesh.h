#pragma once

#include <cstdint>
#include <vector>

#include "engine/api.h"
#include "engine/math.h"

namespace engine {

struct Vertex {
    Vec3 position;
    Vec3 normal; // the direction this point of the surface faces
    Vec2 uv;     // where on the texture this point is; (0, 0) is the top left
    Vec3 color{1.0f, 1.0f, 1.0f};
};

// A shape in normal memory. Every three indices make one triangle.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

// Adds a flat rectangle. `corner` is its bottom left when you look at the front,
// and `right` and `up` are its full edges. The texture repeats uvSize times.
//
// The rectangle is cut into cellsX by cellsY parts. PS1 lighting, fog and
// texture warping are worked out per vertex, so large surfaces need many
// vertices to look good. Real PS1 games had to do the same.
ENGINE_API void AddQuad(MeshData& mesh, Vec3 corner, Vec3 right, Vec3 up, int cellsX, int cellsY,
                        Vec2 uvSize);

// Adds a box. Faces are cut into parts of at most cellSize, and the texture
// repeats uvPerUnit times per unit of length.
ENGINE_API void AddBox(MeshData& mesh, Vec3 center, Vec3 size, float cellSize, float uvPerUnit);

// Adds a round shape. `sides` is the number of parts around it, and `rings` the
// number from top to bottom. The texture goes around it once.
ENGINE_API void AddSphere(MeshData& mesh, Vec3 center, float radius, int sides, int rings);

// Adds an upright cylinder with a closed top and bottom.
ENGINE_API void AddCylinder(MeshData& mesh, Vec3 center, float radius, float height, int sides);

} // namespace engine
