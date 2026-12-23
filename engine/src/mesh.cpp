#include "engine/mesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

namespace engine {

Bounds BoundsOf(const std::vector<MeshPart>& parts) {
    std::optional<Bounds> bounds;
    for (const MeshPart& part : parts) {
        if (part.data.indices.empty()) {
            continue;
        }
        for (const Vertex& vertex : part.data.vertices) {
            const Vec3 p = vertex.position;
            const auto [low, high] = bounds.value_or(Bounds{p, p});
            bounds = {{std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)},
                      {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)}};
        }
    }
    return bounds.value_or(Bounds{});
}

Collider ColliderAround(const Bounds& bounds) {
    return {.shape = Collider::Shape::Mesh,
            .center = (bounds.low + bounds.high) * 0.5f,
            .size = bounds.high - bounds.low};
}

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

namespace {

Vertex Middle(const Vertex& a, const Vertex& b) {
    return {
        .position = (a.position + b.position) * 0.5f,
        .normal = Normalize(a.normal + b.normal),
        .uv = {(a.uv.x + b.uv.x) * 0.5f, (a.uv.y + b.uv.y) * 0.5f},
        .color = (a.color + b.color) * 0.5f,
    };
}

} // namespace

void SplitLongEdges(MeshData& mesh, float longest, float scale) {
    using Triangle = std::array<std::uint32_t, 3>;
    if (longest <= 0.0f || scale <= 0.0f || !mesh.joints.empty()) {
        return;
    }
    const float limit = longest / scale;
    std::vector<std::uint32_t> done;
    std::vector<std::uint32_t> open = std::move(mesh.indices);
    // Both triangles at an edge find the same new corner here.
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> middles;
    while (!open.empty()) {
        std::vector<std::uint32_t> next;
        for (std::size_t i = 0; i + 2 < open.size(); i += 3) {
            const Triangle corner{open[i], open[i + 1], open[i + 2]};
            Triangle middle{}; // middle[n] lies between corner n and the next one
            std::array<bool, 3> isLong{};
            for (std::size_t n = 0; n < 3; ++n) {
                const std::uint32_t a = corner[n];
                const std::uint32_t b = corner[(n + 1) % 3];
                isLong[n] =
                    Length(mesh.vertices[a].position - mesh.vertices[b].position) > limit;
                if (isLong[n]) {
                    const auto [place, isNew] = middles.try_emplace(
                        std::minmax(a, b), static_cast<std::uint32_t>(mesh.vertices.size()));
                    if (isNew) {
                        mesh.vertices.push_back(Middle(mesh.vertices[a], mesh.vertices[b]));
                    }
                    middle[n] = place->second;
                }
            }
            const int count = isLong[0] + isLong[1] + isLong[2];
            if (count == 0) {
                done.insert(done.end(), corner.begin(), corner.end());
            } else if (count == 3) {
                next.insert(next.end(), {corner[0], middle[0], middle[2],   //
                                         middle[0], corner[1], middle[1],   //
                                         middle[2], middle[1], corner[2],   //
                                         middle[0], middle[1], middle[2]});
            } else if (count == 1) {
                const std::size_t n = isLong[0] ? 0 : isLong[1] ? 1 : 2;
                const std::uint32_t top = corner[(n + 2) % 3];
                next.insert(next.end(), {corner[n], middle[n], top, //
                                         middle[n], corner[(n + 1) % 3], top});
            } else {
                // Start after the short edge: both edges at `tip` are long.
                const std::size_t shortEdge = !isLong[0] ? 0 : !isLong[1] ? 1 : 2;
                const std::uint32_t left = corner[shortEdge];
                const std::uint32_t right = corner[(shortEdge + 1) % 3];
                const std::uint32_t tip = corner[(shortEdge + 2) % 3];
                const std::uint32_t rightMiddle = middle[(shortEdge + 1) % 3];
                const std::uint32_t leftMiddle = middle[(shortEdge + 2) % 3];
                next.insert(next.end(), {left, right, rightMiddle,      //
                                         left, rightMiddle, leftMiddle, //
                                         leftMiddle, rightMiddle, tip});
            }
        }
        open = std::move(next);
    }
    mesh.indices = std::move(done);
}

void MakeFlat(MeshData& mesh) {
    MeshData flat;
    flat.vertices.reserve(mesh.indices.size());
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Vertex corners[3];
        for (std::size_t n = 0; n < 3; ++n) {
            corners[n] = mesh.vertices[mesh.indices[i + n]];
            if (!mesh.joints.empty()) {
                flat.joints.push_back(mesh.joints[mesh.indices[i + n]]);
            }
        }
        const Vec3 normal = Normalize(Cross(corners[1].position - corners[0].position,
                                            corners[2].position - corners[0].position));
        for (Vertex& corner : corners) {
            corner.normal = normal;
            flat.indices.push_back(static_cast<std::uint32_t>(flat.vertices.size()));
            flat.vertices.push_back(corner);
        }
    }
    mesh = std::move(flat);
}

void TransformMesh(MeshData& mesh, const Matrix4& matrix) {
    const auto& [x, y, z] = matrix.axes;
    const float volume = Dot(x, Cross(y, z));
    // Normals need their own matrix, because they must stay at a right angle to
    // the surface when it is stretched.
    const float sign = volume < 0.0f ? -1.0f : 1.0f;
    const Matrix4 normals{{Cross(y, z) * sign, Cross(z, x) * sign, Cross(x, y) * sign}, {}};
    for (Vertex& vertex : mesh.vertices) {
        vertex.position = matrix.Point(vertex.position);
        vertex.normal = Normalize(normals.Direction(vertex.normal));
    }
    if (volume < 0.0f) {
        // A mirrored triangle would face the wrong way.
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
        }
    }
}

} // namespace engine
