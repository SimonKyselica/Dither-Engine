// Reads models that were really exported by Blender. tests/assets/make_assets.py
// makes them.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <tuple>
#include <utility>

#include "engine/files.h"
#include "engine/model.h"
#include "engine/path_text.h"

namespace fs = std::filesystem;
using namespace engine;

namespace {

const fs::path kAssets = TEST_ASSETS;
constexpr ModelSettings kUncut{.longestEdge = 0.0f};

// An empty folder that disappears after the test.
struct TemporaryFolder {
    fs::path path =
        fs::temp_directory_path() / ("dither-import-" + std::to_string(std::random_device{}()));
    TemporaryFolder() { fs::create_directories(path); }
    ~TemporaryFolder() { fs::remove_all(path); }
};

const Material* FindMaterial(const Model& model, const std::string& name) {
    for (const auto& [id, material] : model.materials) {
        if (AssetName(id).ends_with("#" + name)) {
            return &material;
        }
    }
    return nullptr;
}

const Model::Mesh& MeshOf(Model& model, const std::string& object) {
    const Entity entity = model.world->Find(object);
    REQUIRE_MESSAGE(model.world->IsValid(entity), "no object called ", object);
    const auto* renderer = model.world->TryGet<MeshRenderer>(entity);
    REQUIRE(renderer);
    const auto mesh = std::find_if(model.meshes.begin(), model.meshes.end(),
                                   [&](const auto& m) { return m.id == renderer->mesh; });
    REQUIRE(mesh != model.meshes.end());
    return *mesh;
}

// The box around an object in the world.
std::pair<Vec3, Vec3> BoxOf(Model& model, const std::string& object) {
    const Matrix4 matrix = model.world->WorldMatrix(model.world->Find(object));
    Vec3 low{1e9f, 1e9f, 1e9f};
    Vec3 high{-1e9f, -1e9f, -1e9f};
    for (const MeshPart& part : MeshOf(model, object).parts) {
        for (const Vertex& vertex : part.data.vertices) {
            const Vec3 p = matrix.Point(vertex.position);
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
    }
    return {low, high};
}

void CheckNear(Vec3 a, Vec3 b) {
    CHECK(a.x == doctest::Approx(b.x).epsilon(0.002).scale(1));
    CHECK(a.y == doctest::Approx(b.y).epsilon(0.002).scale(1));
    CHECK(a.z == doctest::Approx(b.z).epsilon(0.002).scale(1));
}

// Every triangle must face the way its normals say.
void CheckFacing(const Model& model) {
    for (const Model::Mesh& mesh : model.meshes) {
        for (const MeshPart& part : mesh.parts) {
            const auto& vertices = part.data.vertices;
            const auto& indices = part.data.indices;
            for (std::size_t i = 0; i < indices.size(); i += 3) {
                const Vertex& a = vertices[indices[i]];
                const Vec3 facing = Cross(vertices[indices[i + 1]].position - a.position,
                                          vertices[indices[i + 2]].position - a.position);
                CHECK(Dot(Normalize(facing), a.normal) > 0.99f);
            }
        }
    }
}

} // namespace

TEST_CASE("all formats give the same room") {
    for (const std::string file :
         {"room.glb", "separate.gltf", "room.obj", "default settings.glb"}) {
        CAPTURE(file);
        Model model = LoadModel(kAssets, file, kUncut);
        REQUIRE_MESSAGE(model.error.empty(), model.error);
        for (const std::string& warning : model.warnings) {
            FAIL_CHECK(warning);
        }
        CheckFacing(model);
        const bool isObj = file == "room.obj";
        REQUIRE(model.world->Roots().size() == 1);
        CHECK(model.world->Get<Name>(model.world->Roots()[0]).value ==
              file.substr(0, file.find('.')));

        // Blender's Z axis points up, and ours is Y.
        auto [low, high] = BoxOf(model, "Wall");
        CheckNear(low, {-3, 1, -1});
        CheckNear(high, {3, 3, 1});
        std::tie(low, high) = BoxOf(model, "Handle"); // moves with the turned door
        CheckNear((low + high) * 0.5f, {4.433f, 1, -0.25f});
        std::tie(low, high) = BoxOf(model, "Mirrored");
        CheckNear(low, {-0.5f, 0.5f, -9});
        CheckNear(high, {0.5f, 1.5f, -7});

        // Two materials make two parts.
        CHECK(MeshOf(model, "Wall").parts.size() == 2);
        CHECK(AssetName(MeshOf(model, "Wall").parts[0].material).ends_with("#Brick"));
        CHECK(MeshOf(model, "Door").parts.size() == 1);

        // The colours painted on the door: dark at the bottom.
        const MeshData& door = MeshOf(model, "Door").parts[0].data;
        const Matrix4 placement = model.world->WorldMatrix(model.world->Find("Door"));
        for (const Vertex& vertex : door.vertices) {
            const float shade = placement.Point(vertex.position).y < 1.0f ? 0.502f : 1.0f;
            CHECK(vertex.color.y == doctest::Approx(shade).epsilon(0.01));
        }
        CHECK(MeshOf(model, "Wall").parts[0].data.vertices[0].color == Vec3{1, 1, 1});

        // The texture is turned by 30 degrees, repeated and moved. These are the
        // corners as Blender itself computes them, counted from the bottom left.
        const MeshData& tiles = MeshOf(model, "Tiles").parts[0].data;
        CHECK(tiles.vertices.size() == 4);
        if (!isObj) { // .obj files cannot store a turned texture
            const float c = std::cos(30 * kDegreesToRadians);
            const float s = std::sin(30 * kDegreesToRadians);
            const Matrix4 place = model.world->WorldMatrix(model.world->Find("Tiles"));
            for (const Vertex& vertex : tiles.vertices) {
                const Vec3 p = place.Point(vertex.position);
                const float u = (p.x + 5.5f) * 4;
                const float v = (-4.5f - p.z) * 2;
                CHECK(vertex.uv.x == doctest::Approx(u * c - v * s + 0.25f).epsilon(0.001));
                CHECK(1.0f - vertex.uv.y == doctest::Approx(u * s + v * c + 0.1f).epsilon(0.001));
            }
        }

        // An object without a shape is still useful, as a mark for the game.
        CHECK((model.world->Find("Spawn point") != kNoEntity) == !isObj);
    }
}

TEST_CASE("materials keep their meaning") {
    for (const std::string file : {"room.glb", "room.obj"}) {
        CAPTURE(file);
        const Model model = LoadModel(kAssets, file, kUncut);
        const Material* brick = FindMaterial(model, "Brick");
        REQUIRE(brick);
        CHECK(brick->tint == Vec3{1, 1, 1});
        CHECK(brick->lit);
        CHECK(brick->texture != AssetId::None);
        const Material* paint = FindMaterial(model, "Paint");
        REQUIRE(paint);
        CHECK(paint->tint.x == doctest::Approx(0.735f).epsilon(0.01)); // as Blender shows it
        CHECK(paint->tint.y == 0.0f);
        CHECK(paint->texture == AssetId::None);
        const Material* glass = FindMaterial(model, "Glass");
        REQUIRE(glass);
        CHECK(glass->blend == Material::Blend::Glass);
        CHECK(glass->opacity == doctest::Approx(0.25f));
        const Material* wire = FindMaterial(model, "Wire");
        REQUIRE(wire);
        CHECK(wire->blend == Material::Blend::Cutout);
        CHECK(wire->texture != brick->texture);
        const Material* bulb = FindMaterial(model, "Bulb");
        REQUIRE(bulb);
        CHECK_FALSE(bulb->lit);
        CHECK(bulb->tint.x == 1.0f);
        CHECK(bulb->tint.y == doctest::Approx(0.735f).epsilon(0.01));
    }
    const Model model = LoadModel(kAssets, "room.glb", kUncut);
    CHECK(FindMaterial(model, "Wire")->twoSided);
    CHECK_FALSE(FindMaterial(model, "Brick")->twoSided);
}

TEST_CASE("pictures come from inside the file or from beside it") {
    const Model packed = LoadModel(kAssets, "room.glb");
    REQUIRE(packed.textures.size() == 2);
    const auto& [id, checker] = packed.textures[0];
    CHECK(AssetName(id) == "room.glb#checker");
    REQUIRE(checker.width == 8);
    CHECK(checker.At(0, 7)[0] == 255); // red at the bottom left
    CHECK(checker.At(0, 0)[2] == 255); // blue at the top left
    CHECK(packed.textures[1].second.At(0, 0)[3] == 0);

    for (const std::string file : {"separate.gltf", "room.obj"}) {
        const Model separate = LoadModel(kAssets, file);
        CHECK(separate.textures.empty());
        CHECK(AssetName(FindMaterial(separate, "Brick")->texture) == "checker.png");
    }
}

TEST_CASE("a file with one object becomes one entity") {
    Model model = LoadModel(kAssets, "one.glb", kUncut);
    REQUIRE(model.error.empty());
    const Entity top = model.world->Roots()[0];
    CHECK(model.world->Children(top).empty());
    CHECK(model.world->Get<Transform>(top).position == Vec3{});
    CheckFacing(model);
    // It stays where it was in Blender, turned as it was.
    const auto [low, high] = BoxOf(model, "one");
    CheckNear((low + high) * 0.5f, {4.433f, 1, -0.25f});
    CHECK(high.x - low.x == doctest::Approx(0.2732f).epsilon(0.01));

    const auto [bigLow, bigHigh] = [&] {
        Model big = LoadModel(kAssets, "one.glb", {.scale = 10.0f, .longestEdge = 0.0f});
        return BoxOf(big, "one");
    }();
    CheckNear(bigHigh, high * 10.0f);
}

TEST_CASE("the size setting changes the whole model") {
    Model model = LoadModel(kAssets, "room.glb", {.scale = 0.5f, .longestEdge = 0.0f});
    const auto [low, high] = BoxOf(model, "Handle");
    CheckNear((low + high) * 0.5f, {2.2165f, 0.5f, -0.125f});
}

TEST_CASE("every object with a shape is solid, unless you turn it off") {
    for (const bool solid : {true, false}) {
        Model model = LoadModel(kAssets, "room.glb", {.solid = solid});
        World& world = *model.world;
        int objects = 0;
        for (auto [entity, object] : world.View<MeshRenderer>().each()) {
            ++objects;
            const Collider* collider = world.TryGet<Collider>(entity);
            REQUIRE((collider != nullptr) == solid);
            if (collider) {
                CHECK(collider->shape == Collider::Shape::Mesh);
                CHECK(Length(collider->size) > 0.1f); // ready for another shape
                CHECK_FALSE(collider->trigger);
            }
        }
        CHECK(objects > 2);
        CHECK(world.View<Collider>().size() == (solid ? static_cast<std::size_t>(objects) : 0));
    }
}

TEST_CASE("objects that share a shape in Blender share it here") {
    Model model = LoadModel(kAssets, "room.glb");
    CHECK(MeshOf(model, "Handle").id == MeshOf(model, "Twin").id);
}

TEST_CASE("large triangles are cut without changing the shape") {
    Model whole = LoadModel(kAssets, "room.glb", kUncut);
    Model cut = LoadModel(kAssets, "room.glb", {.longestEdge = 1.0f});
    CheckFacing(cut);
    const auto area = [](const Model::Mesh& mesh) {
        float total = 0.0f;
        for (const MeshPart& part : mesh.parts) {
            const auto& v = part.data.vertices;
            const auto& index = part.data.indices;
            for (std::size_t i = 0; i < index.size(); i += 3) {
                total += Length(Cross(v[index[i + 1]].position - v[index[i]].position,
                                      v[index[i + 2]].position - v[index[i]].position)) / 2;
            }
        }
        return total;
    };
    CHECK(area(MeshOf(cut, "Wall")) == doctest::Approx(area(MeshOf(whole, "Wall"))));
    CHECK(BoxOf(cut, "Wall") == BoxOf(whole, "Wall"));
    // The wall is stretched to three times its size in Blender. That counts.
    const Matrix4 placement = cut.world->WorldMatrix(cut.world->Find("Wall"));
    for (const MeshPart& part : MeshOf(cut, "Wall").parts) {
        const auto& v = part.data.vertices;
        const auto& index = part.data.indices;
        for (std::size_t i = 0; i < index.size(); ++i) {
            const std::size_t next = i % 3 == 2 ? i - 2 : i + 1;
            CHECK(Length(placement.Direction(v[index[i]].position - v[index[next]].position)) <=
                  3.0f * 1.0f + 0.001f);
        }
    }
    CHECK(MeshOf(cut, "Handle").parts[0].data.indices.size() == 36); // already small
}

TEST_CASE("cutting leaves no gaps and stops for huge surfaces") {
    // A fan of very uneven triangles. Every inner edge must belong to exactly
    // two triangles afterwards.
    MeshData mesh;
    mesh.vertices.push_back({.position = {0, 0, 0}});
    for (int i = 0; i < 12; ++i) {
        const float angle = static_cast<float>(i) * kPi / 6.0f;
        const float distance = 1.0f + static_cast<float>(i * i % 7) * 2.3f;
        mesh.vertices.push_back(
            {.position = {std::cos(angle) * distance, std::sin(angle) * distance, 0}});
    }
    for (std::uint32_t i = 0; i < 12; ++i) {
        mesh.indices.insert(mesh.indices.end(), {0, i + 1, (i + 1) % 12 + 1});
    }
    SplitLongEdges(mesh, 0.7f);
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        const std::size_t next = i % 3 == 2 ? i - 2 : i + 1;
        const auto a = mesh.indices[i];
        const auto b = mesh.indices[next];
        CHECK(Length(mesh.vertices[a].position - mesh.vertices[b].position) <= 0.7001f);
        ++edges[std::minmax(a, b)];
    }
    for (const auto& [edge, count] : edges) {
        const auto isOuter = [&](std::uint32_t index) {
            // Points on the outside lie on a line between two outer corners.
            for (int i = 1; i <= 12; ++i) {
                const Vec3 a = mesh.vertices[static_cast<std::size_t>(i)].position;
                const Vec3 b = mesh.vertices[static_cast<std::size_t>(i % 12 + 1)].position;
                const Vec3 p = mesh.vertices[index].position;
                if (Length(Cross(p - a, b - a)) < 0.001f * Length(b - a) &&
                    Dot(p - a, b - a) > -0.001f && Dot(p - b, a - b) > -0.001f) {
                    return true;
                }
            }
            return false;
        };
        const bool outside = isOuter(edge.first) && isOuter(edge.second);
        CHECK((count == 2 || (count == 1 && outside)));
    }

    const TemporaryFolder folder;
    std::ofstream(folder.path / "huge.obj")
        << "v -5000 0 5000\nv 5000 0 5000\nv 5000 0 -5000\nv -5000 0 -5000\nf 1 2 3 4\n";
    const Model huge = LoadModel(folder.path, "huge.obj");
    REQUIRE(huge.error.empty());
    CHECK(huge.meshes[0].parts[0].data.indices.size() / 3 > 1000);
    CHECK(huge.meshes[0].parts[0].data.indices.size() / 3 < 40000);
}

TEST_CASE("files that cannot be used say why") {
    CHECK(LoadModel(kAssets, "nothing.glb").error == "The file does not exist.");
    CHECK(LoadModel(kAssets, "checker.png").error.find(".glb") != std::string::npos);
    CHECK(LoadModel(kAssets, "compressed.glb").error.find("Compression") != std::string::npos);

    const TemporaryFolder folder;
    const std::string whole = *ReadWholeFile(kAssets / "room.glb");
    const auto write = [&](const char* name, const std::string& contents) {
        std::ofstream(folder.path / name, std::ios::binary) << contents;
    };
    write("text.glb", "this is not a model");
    CHECK_FALSE(LoadModel(folder.path, "text.glb").error.empty());
    write("empty.glb", "");
    CHECK_FALSE(LoadModel(folder.path, "empty.glb").error.empty());
    write("empty.obj", "");
    CHECK(LoadModel(folder.path, "empty.obj").error == "There is no visible object in this file.");
    fs::copy_file(kAssets / "separate.gltf", folder.path / "alone.gltf");
    CHECK(LoadModel(folder.path, "alone.gltf").error.find(".bin") != std::string::npos);

    // Half a file, as if Blender was still writing it, and files with damage in
    // random places. None of them may crash.
    for (std::size_t size = 0; size < whole.size(); size += whole.size() / 60) {
        write("half.glb", whole.substr(0, size));
        CHECK_FALSE(LoadModel(folder.path, "half.glb").error.empty());
    }
    std::mt19937 random(1);
    for (int i = 0; i < 300; ++i) {
        std::string damaged = whole;
        for (int n = 0; n < 4; ++n) {
            damaged[random() % damaged.size()] = static_cast<char>(random());
        }
        write("damaged.glb", damaged);
        LoadModel(folder.path, "damaged.glb");
    }
    const std::string obj = *ReadWholeFile(kAssets / "room.obj");
    for (int i = 0; i < 200; ++i) {
        std::string damaged = obj;
        for (int n = 0; n < 4; ++n) {
            damaged[random() % damaged.size()] = static_cast<char>(' ' + random() % 90);
        }
        write("damaged.obj", damaged);
        LoadModel(folder.path, "damaged.obj");
    }
}

TEST_CASE("models find their files, also with difficult names") {
    const TemporaryFolder folder;
    const fs::path models = folder.path / "models" / PathFromText("žltá izba");
    fs::create_directories(models);
    fs::create_directories(folder.path / "textures");
    for (const char* name : {"separate.gltf", "separate.bin", "checker.png"}) {
        fs::copy_file(kAssets / name, models / name);
    }
    fs::copy_file(kAssets / "fence.png", folder.path / "textures" / "fence.png");
    const std::string name = "models/žltá izba/separate.gltf";
    const Model model = LoadModel(folder.path, name);
    CHECK_MESSAGE(model.error.empty(), model.error);
    CHECK(model.warnings.empty());
    CHECK(AssetName(FindMaterial(model, "Brick")->texture) == "models/žltá izba/checker.png");
    CHECK(AssetName(FindMaterial(model, "Wire")->texture) == "textures/fence.png");
    REQUIRE(model.companions.size() == 1);
    CHECK(fs::equivalent(model.companions[0], models / "separate.bin"));

    // Blender does not mark the space in the name of the .mtl file.
    std::string obj = *ReadWholeFile(kAssets / "room.obj");
    obj.replace(obj.find("room.mtl"), 8, "my room.mtl");
    std::ofstream(models / "my room.obj", std::ios::binary) << obj;
    std::string mtl = *ReadWholeFile(kAssets / "room.mtl");
    mtl.replace(mtl.find("checker.png"), 11, "C:\\Users\\Somebody\\Pictures\\checker.png");
    std::ofstream(models / "my room.mtl", std::ios::binary) << mtl;
    const Model second = LoadModel(folder.path, "models/žltá izba/my room.obj");
    CHECK(second.warnings.empty());
    REQUIRE(FindMaterial(second, "Brick"));
    CHECK(AssetName(FindMaterial(second, "Brick")->texture) == "models/žltá izba/checker.png");
    CHECK(FilesNeededBy(models / "my room.obj").size() == 2); // one picture is elsewhere
    CHECK(FilesNeededBy(kAssets / "room.obj").size() == 3);
    CHECK(FilesNeededBy(kAssets / "separate.gltf").size() == 3);
    CHECK(FilesNeededBy(kAssets / "room.glb").empty());

    fs::remove(models / "checker.png");
    const Model without = LoadModel(folder.path, name);
    CHECK(without.error.empty());
    REQUIRE(without.warnings.size() == 1);
    CHECK(without.warnings[0].find("checker.png") != std::string::npos);
    CHECK(AssetName(FindMaterial(without, "Brick")->texture) == "models/žltá izba/checker.png");
}

TEST_CASE("simple .obj files from other programs work") {
    const TemporaryFolder folder;
    // No normals, no material, a corner list that counts backwards, and a shape
    // with a bay, which needs more than a simple fan of triangles.
    std::ofstream(folder.path / "arrow.obj") << "v 0 0 0\nv 4 0 0\nv 4 4 0\nv 2 1 0\nv 0 4 0\n"
                                             << "f -5 -4 -3 -2 -1\n";
    Model model = LoadModel(folder.path, "arrow.obj", kUncut);
    REQUIRE(model.error.empty());
    const MeshData& mesh = model.meshes[0].parts[0].data;
    CHECK(mesh.indices.size() == 9);
    float area = 0.0f;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const Vec3 cross = Cross(mesh.vertices[mesh.indices[i + 1]].position -
                                     mesh.vertices[mesh.indices[i]].position,
                                 mesh.vertices[mesh.indices[i + 2]].position -
                                     mesh.vertices[mesh.indices[i]].position);
        CHECK(cross.z > 0.0f);
        area += cross.z / 2;
        CheckNear(mesh.vertices[mesh.indices[i]].normal, {0, 0, 1});
    }
    CHECK(area == doctest::Approx(10.0f)); // the square without the bay
}
