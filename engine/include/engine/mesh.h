#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/components.h"
#include "engine/math.h"
#include "engine/matrix.h"

namespace engine {

struct Vertex {
    Vec3 position;
    Vec3 normal; // the direction this point of the surface faces
    Vec2 uv;     // where on the texture this point is; (0, 0) is the top left
    Vec3 color{1.0f, 1.0f, 1.0f};
};

// Which joints a corner follows, and how much. See Skeleton. The shares together are 1.
struct JointShares {
    std::array<std::uint16_t, 4> joints{};
    std::array<float, 4> shares{1.0f, 0.0f, 0.0f, 0.0f};
};

// A shape in normal memory. Every three indices make one triangle.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<JointShares> joints; // one for each vertex, or none if it has no bones
};

// The part of a mesh that has the same material everywhere.
struct MeshPart {
    MeshData data;
    AssetId material = AssetId::None;
};

// A box around a mesh, before it is moved, turned or scaled.
struct Bounds {
    Vec3 low;
    Vec3 high;
};

// The parts must have at least one corner together.
ENGINE_API Bounds BoundsOf(const std::vector<MeshPart>& parts);

// A Collider that follows the mesh, and that fits around it if you choose another
// shape later.
ENGINE_API Collider ColliderAround(const Bounds& bounds);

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

// Cuts triangles until no edge is longer than this, without changing the shape.
// Light, fog and texture warping are worked out per corner, so a large wall with
// only four corners would look wrong. Lengths are multiplied by `scale` first,
// for meshes that will be shown larger. Triangles that share an edge are always
// cut at the same point, so no gaps appear. Meshes with bones stay as they are.
ENGINE_API void SplitLongEdges(MeshData& mesh, float longest, float scale = 1.0f);

// Gives every triangle its own corners, with normals that make it look flat.
ENGINE_API void MakeFlat(MeshData& mesh);

// Moves, turns and scales the corners themselves.
ENGINE_API void TransformMesh(MeshData& mesh, const Matrix4& matrix);

} // namespace engine
