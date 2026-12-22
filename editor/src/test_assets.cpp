#include "test_assets.h"

#include <algorithm>
#include <cmath>

using namespace engine;

namespace {

constexpr int kTextureSize = 128;

// --- Textures ---------------------------------------------------------------

// A repeatable random number from 0 to 1 for a point on a grid.
float RandomAt(int x, int y, int seed) {
    auto value = static_cast<std::uint32_t>(x) * 374761393u +
                 static_cast<std::uint32_t>(y) * 668265263u +
                 static_cast<std::uint32_t>(seed) * 2246822519u;
    value = (value ^ (value >> 13)) * 1274126177u;
    value ^= value >> 16;
    return static_cast<float>(value & 0xFFFF) / 65535.0f;
}

// Smooth random spots, about `cells` of them across the texture. It repeats at
// the edges, so tiles fit together without a seam.
float Noise(int x, int y, int cells, int seed) {
    const float scale = static_cast<float>(cells) / static_cast<float>(kTextureSize);
    const float px = static_cast<float>(x) * scale;
    const float py = static_cast<float>(y) * scale;
    const int x0 = static_cast<int>(px);
    const int y0 = static_cast<int>(py);
    const auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float tx = smooth(px - static_cast<float>(x0));
    const float ty = smooth(py - static_cast<float>(y0));
    const auto corner = [&](int cx, int cy) { return RandomAt(cx % cells, cy % cells, seed); };
    const float top = std::lerp(corner(x0, y0), corner(x0 + 1, y0), tx);
    const float bottom = std::lerp(corner(x0, y0 + 1), corner(x0 + 1, y0 + 1), tx);
    return std::lerp(top, bottom, ty);
}

template <typename ColorAt>
ImageData PaintTexture(ColorAt colorAt) {
    ImageData image(kTextureSize, kTextureSize);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            const Vec3 color = colorAt(x, y);
            const auto toByte = [](float value) {
                return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
            };
            std::uint8_t* pixel = image.At(x, y);
            pixel[0] = toByte(color.x);
            pixel[1] = toByte(color.y);
            pixel[2] = toByte(color.z);
            pixel[3] = 255;
        }
    }
    return image;
}

ImageData BrickTexture() {
    return PaintTexture([](int x, int y) {
        constexpr int kBrickWidth = 32;
        constexpr int kBrickHeight = 16;
        const int row = y / kBrickHeight;
        const int shifted = (x + (row % 2) * kBrickWidth / 2) % kTextureSize;
        const float dirt = 0.75f + 0.4f * Noise(x, y, 8, 1);
        const float grain = 0.88f + 0.24f * RandomAt(x, y, 2);
        const bool mortar = shifted % kBrickWidth < 2 || y % kBrickHeight < 2;
        if (mortar) {
            return Vec3{0.24f, 0.22f, 0.21f} * (dirt * grain);
        }
        const float shade = 0.75f + 0.45f * RandomAt(shifted / kBrickWidth, row, 3);
        return Vec3{0.56f, 0.31f, 0.24f} * (shade * dirt * grain);
    });
}

ImageData FloorTexture() {
    return PaintTexture([](int x, int y) {
        constexpr int kTile = kTextureSize / 2;
        const bool dark = (x / kTile + y / kTile) % 2 == 0;
        const bool gap = x % kTile < 2 || y % kTile < 2;
        const float dirt = 0.7f + 0.5f * Noise(x, y, 6, 4);
        const float grain = 0.92f + 0.16f * RandomAt(x, y, 5);
        const Vec3 color = gap    ? Vec3{0.12f, 0.12f, 0.13f}
                           : dark ? Vec3{0.27f, 0.31f, 0.32f}
                                  : Vec3{0.55f, 0.54f, 0.47f};
        return color * (dirt * grain);
    });
}

ImageData CeilingTexture() {
    return PaintTexture([](int x, int y) {
        const bool seam = x < 2 || y < 2;
        const float stain = 0.65f + 0.5f * Noise(x, y, 4, 6);
        const float grain = 0.92f + 0.16f * RandomAt(x, y, 7);
        return Vec3{0.36f, 0.36f, 0.34f} * (stain * grain * (seam ? 0.45f : 1.0f));
    });
}

ImageData CrateTexture() {
    return PaintTexture([](int x, int y) {
        constexpr int kFrame = 14;
        constexpr int kPlank = 25;
        const int last = kTextureSize - 1;
        const int edge = std::min({x, y, last - x, last - y});
        const bool frame = edge < kFrame;
        const bool sideFrame = frame && std::min(x, last - x) < kFrame;
        const bool gap = edge < 2 || edge == kFrame || (!frame && (x - kFrame) % kPlank < 2);
        // Stretching the noise along one direction gives wood grain.
        const float grain = (sideFrame || !frame) ? Noise(x * 4 % kTextureSize, y / 4, 32, 8)
                                                  : Noise(x / 4, y * 4 % kTextureSize, 32, 9);
        const float plank = 0.85f + 0.3f * RandomAt((x - kFrame) / kPlank, frame ? 1 : 0, 10);
        const float shade = (0.72f + 0.45f * grain) * (frame ? 1.15f : plank);
        return Vec3{0.58f, 0.42f, 0.24f} * (gap ? 0.4f : shade);
    });
}

// --- Shapes -----------------------------------------------------------------

// Darkens the places where walls meet the floor and ceiling. This is painted
// into the vertex colours, as PS1 artists did, and costs nothing while playing.
void DarkenWallEdges(MeshData& mesh, float ceilingHeight) {
    for (Vertex& vertex : mesh.vertices) {
        const float toEdge = std::min(vertex.position.y, ceilingHeight - vertex.position.y);
        vertex.color = vertex.color * std::lerp(0.5f, 1.0f, std::clamp(toEdge, 0.0f, 1.0f));
    }
}

void DarkenFloorEdges(MeshData& mesh, float halfWidth, float halfLength) {
    for (Vertex& vertex : mesh.vertices) {
        const float toEdge = std::min(halfWidth - std::abs(vertex.position.x),
                                      halfLength - std::abs(vertex.position.z));
        vertex.color = vertex.color * std::lerp(0.55f, 1.0f, std::clamp(toEdge, 0.0f, 1.0f));
    }
}

constexpr float kHall = 6.0f; // half the width and length of the hall
constexpr float kHallHeight = 4.0f;
constexpr float kDoor = 1.5f; // half the width of the corridor
constexpr float kDoorHeight = 3.0f;
constexpr float kSegment = 6.0f; // length of one piece of corridor

MeshData HallWalls() {
    MeshData mesh;
    const float full = kHall * 2.0f;
    const float side = kHall - kDoor;
    const float above = kHallHeight - kDoorHeight;
    AddQuad(mesh, {kHall, 0, -kHall}, {0, 0, full}, {0, kHallHeight, 0}, 12, 4, {6, 2});  // east
    AddQuad(mesh, {-kHall, 0, kHall}, {0, 0, -full}, {0, kHallHeight, 0}, 12, 4, {6, 2}); // west
    AddQuad(mesh, {kHall, 0, kHall}, {-full, 0, 0}, {0, kHallHeight, 0}, 12, 4, {6, 2});  // south
    // The north wall has a doorway, so it is made of three parts.
    AddQuad(mesh, {-kHall, 0, -kHall}, {side, 0, 0}, {0, kHallHeight, 0}, 5, 4, {2.25f, 2});
    AddQuad(mesh, {kDoor, 0, -kHall}, {side, 0, 0}, {0, kHallHeight, 0}, 5, 4, {2.25f, 2});
    AddQuad(mesh, {-kDoor, kDoorHeight, -kHall}, {kDoor * 2, 0, 0}, {0, above, 0}, 3, 1,
            {1.5f, 0.5f});
    DarkenWallEdges(mesh, kHallHeight);
    return mesh;
}

MeshData FlatSurface(float halfWidth, float halfLength, bool facingUp) {
    MeshData mesh;
    const float width = halfWidth * 2.0f;
    const float length = halfLength * 2.0f;
    const float direction = facingUp ? 1.0f : -1.0f;
    AddQuad(mesh, {-halfWidth, 0, halfLength * direction}, {width, 0, 0},
            {0, 0, -length * direction}, static_cast<int>(width), static_cast<int>(length),
            {width * 0.5f, length * 0.5f});
    DarkenFloorEdges(mesh, halfWidth, halfLength);
    return mesh;
}

// One piece of corridor, centred on its own origin. The pieces share this mesh.
MeshData CorridorWalls() {
    MeshData mesh;
    const float half = kSegment * 0.5f;
    AddQuad(mesh, {-kDoor, 0, half}, {0, 0, -kSegment}, {0, kDoorHeight, 0}, 6, 3, {3, 1.5f});
    AddQuad(mesh, {kDoor, 0, -half}, {0, 0, kSegment}, {0, kDoorHeight, 0}, 6, 3, {3, 1.5f});
    DarkenWallEdges(mesh, kDoorHeight);
    return mesh;
}

} // namespace

void CreateTestAssets(Renderer& renderer) {
    renderer.SetTexture(Asset("test/brick"), BrickTexture());
    renderer.SetTexture(Asset("test/tiles"), FloorTexture());
    renderer.SetTexture(Asset("test/ceiling"), CeilingTexture());
    renderer.SetTexture(Asset("test/wood"), CrateTexture());

    renderer.SetMesh(Asset("test/hall_walls"), HallWalls());
    renderer.SetMesh(Asset("test/hall_floor"), FlatSurface(kHall, kHall, true));
    renderer.SetMesh(Asset("test/hall_ceiling"), FlatSurface(kHall, kHall, false));
    renderer.SetMesh(Asset("test/corridor_walls"), CorridorWalls());
    renderer.SetMesh(Asset("test/corridor_floor"), FlatSurface(kDoor, kSegment * 0.5f, true));
    renderer.SetMesh(Asset("test/corridor_ceiling"), FlatSurface(kDoor, kSegment * 0.5f, false));

    MeshData corridorEnd;
    AddQuad(corridorEnd, {-kDoor, 0, 0}, {kDoor * 2, 0, 0}, {0, kDoorHeight, 0}, 3, 3,
            {1.5f, 1.5f});
    renderer.SetMesh(Asset("test/corridor_end"), corridorEnd);

    MeshData pillar;
    AddBox(pillar, {0, kHallHeight * 0.5f, 0}, {0.8f, kHallHeight, 0.8f}, 1.0f, 0.5f);
    DarkenWallEdges(pillar, kHallHeight);
    renderer.SetMesh(Asset("test/pillar"), pillar);

    MeshData crate;
    AddBox(crate, {}, {1, 1, 1}, 0.5f, 1.0f);
    renderer.SetMesh(Asset("test/crate"), crate);

    MeshData lamp;
    AddBox(lamp, {}, {0.7f, 0.12f, 0.35f}, 1.0f, 1.0f);
    renderer.SetMesh(Asset("test/lamp"), lamp);
}
