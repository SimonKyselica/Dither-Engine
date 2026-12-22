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

void AddSphere(MeshData& mesh, Vec3 center, float radius, int sides, int rings) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float height = std::cos(v * kPi);
        const float width = std::sin(v * kPi);
        for (int side = 0; side <= sides; ++side) {
            const float u = static_cast<float>(side) / static_cast<float>(sides);
            const float angle = u * 2.0f * kPi;
            const Vec3 outwards{std::sin(angle) * width, height, std::cos(angle) * width};
            mesh.vertices.push_back({
                .position = center + outwards * radius,
                .normal = outwards,
                .uv = {u, v},
            });
        }
    }
    const auto rowLength = static_cast<std::uint32_t>(sides + 1);
    for (int ring = 0; ring < rings; ++ring) {
        for (int side = 0; side < sides; ++side) {
            const std::uint32_t topLeft = first + static_cast<std::uint32_t>(ring) * rowLength +
                                          static_cast<std::uint32_t>(side);
            const std::uint32_t bottomLeft = topLeft + rowLength;
            // At the poles, one of the two triangles has no size.
            if (ring > 0) {
                mesh.indices.insert(mesh.indices.end(), {topLeft, bottomLeft + 1, topLeft + 1});
            }
            if (ring + 1 < rings) {
                mesh.indices.insert(mesh.indices.end(), {topLeft, bottomLeft, bottomLeft + 1});
            }
        }
    }
}

void AddCylinder(MeshData& mesh, Vec3 center, float radius, float height, int sides) {
    const auto pointAt = [&](int side) {
        const float angle = static_cast<float>(side) / static_cast<float>(sides) * 2.0f * kPi;
        return Vec3{std::sin(angle), 0.0f, std::cos(angle)};
    };
    const Vec3 up{0.0f, height * 0.5f, 0.0f};

    const auto wall = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int side = 0; side <= sides; ++side) {
        const Vec3 outwards = pointAt(side);
        const float u = static_cast<float>(side) / static_cast<float>(sides);
        const Vec3 middle = center + outwards * radius;
        mesh.vertices.push_back({.position = middle + up, .normal = outwards, .uv = {u, 0.0f}});
        mesh.vertices.push_back({.position = middle - up, .normal = outwards, .uv = {u, 1.0f}});
    }
    for (int side = 0; side < sides; ++side) {
        const std::uint32_t top = wall + static_cast<std::uint32_t>(side) * 2;
        mesh.indices.insert(mesh.indices.end(),
                            {top, top + 1, top + 3, top, top + 3, top + 2});
    }

    for (const float direction : {1.0f, -1.0f}) {
        const auto middle = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 normal{0.0f, direction, 0.0f};
        mesh.vertices.push_back(
            {.position = center + up * direction, .normal = normal, .uv = {0.5f, 0.5f}});
        for (int side = 0; side <= sides; ++side) {
            const Vec3 outwards = pointAt(side);
            mesh.vertices.push_back({
                .position = center + outwards * radius + up * direction,
                .normal = normal,
                .uv = {0.5f + outwards.x * 0.5f, 0.5f + outwards.z * 0.5f * direction},
            });
        }
        for (int side = 0; side < sides; ++side) {
            const std::uint32_t current = middle + 1 + static_cast<std::uint32_t>(side);
            if (direction > 0.0f) {
                mesh.indices.insert(mesh.indices.end(), {middle, current, current + 1});
            } else {
                mesh.indices.insert(mesh.indices.end(), {middle, current + 1, current});
            }
        }
    }
}

} // namespace engine
