#include "engine/mesh.h"

#include <algorithm>
#include <cmath>

namespace engine {

void AddQuad(MeshData& mesh, Vec3 corner, Vec3 right, Vec3 up, int cellsX, int cellsY,
             Vec2 uvSize) {
    const Vec3 normal = Normalize(Cross(right, up));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int y = 0; y <= cellsY; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(cellsY);
        for (int x = 0; x <= cellsX; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(cellsX);
            mesh.vertices.push_back({
                .position = corner + right * u + up * v,
                .normal = normal,
                .uv = {u * uvSize.x, (1.0f - v) * uvSize.y},
            });
        }
    }

    // Triangles list their corners counter-clockwise as seen from the front.
    // The graphics card skips triangles that it sees from behind.
    const auto rowLength = static_cast<std::uint32_t>(cellsX + 1);
    for (int y = 0; y < cellsY; ++y) {
        for (int x = 0; x < cellsX; ++x) {
            const std::uint32_t bottomLeft =
                first + static_cast<std::uint32_t>(y) * rowLength + static_cast<std::uint32_t>(x);
            const std::uint32_t topLeft = bottomLeft + rowLength;
            for (const std::uint32_t index : {bottomLeft, bottomLeft + 1, topLeft + 1,
                                              bottomLeft, topLeft + 1, topLeft}) {
                mesh.indices.push_back(index);
            }
        }
    }
}

void AddBox(MeshData& mesh, Vec3 center, Vec3 size, float cellSize, float uvPerUnit) {
    const Vec3 half = size * 0.5f;
    const auto addFace = [&](Vec3 corner, Vec3 right, Vec3 up) {
        const float width = Length(right);
        const float height = Length(up);
        const auto cells = [cellSize](float length) {
            return std::max(1, static_cast<int>(std::ceil(length / cellSize)));
        };
        AddQuad(mesh, center + corner, right, up, cells(width), cells(height),
                {width * uvPerUnit, height * uvPerUnit});
    };
    addFace({-half.x, -half.y, half.z}, {size.x, 0, 0}, {0, size.y, 0});   // front
    addFace({half.x, -half.y, -half.z}, {-size.x, 0, 0}, {0, size.y, 0});  // back
    addFace({half.x, -half.y, half.z}, {0, 0, -size.z}, {0, size.y, 0});   // right
    addFace({-half.x, -half.y, -half.z}, {0, 0, size.z}, {0, size.y, 0});  // left
    addFace({-half.x, half.y, half.z}, {size.x, 0, 0}, {0, 0, -size.z});   // top
    addFace({-half.x, -half.y, -half.z}, {size.x, 0, 0}, {0, 0, size.z});  // bottom
}

} // namespace engine
