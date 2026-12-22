#include <doctest/doctest.h>

#include "engine/camera_view.h"
#include "engine/mesh.h"
#include "render/light_list.h"
#include "render/view_volume.h"

using namespace engine;

namespace {

void CheckNear(Vec3 actual, Vec3 expected) {
    CHECK(actual.x == doctest::Approx(expected.x).epsilon(0.001));
    CHECK(actual.y == doctest::Approx(expected.y).epsilon(0.001));
    CHECK(actual.z == doctest::Approx(expected.z).epsilon(0.001));
}

} // namespace

TEST_CASE("camera directions") {
    CameraView camera;
    CheckNear(camera.Forward(), {0, 0, -1});
    CheckNear(camera.Right(), {1, 0, 0});
    CheckNear(camera.Up(), {0, 1, 0});

    camera.yaw = 90.0f; // a quarter turn to the left
    CheckNear(camera.Forward(), {-1, 0, 0});
    CheckNear(camera.Right(), {0, 0, -1});

    camera = {};
    camera.pitch = 90.0f; // straight up
    CheckNear(camera.Forward(), {0, 1, 0});
    CheckNear(camera.Up(), {0, 0, 1});
}

TEST_CASE("only objects in view count as visible") {
    const ViewVolume view({.position = {0, 0, 0}, .fieldOfView = 90.0f}, 1.0f, 0.1f, 20.0f);

    CHECK(view.Touches({0, 0, -5}, 1.0f));
    CHECK_FALSE(view.Touches({0, 0, 5}, 1.0f));     // behind
    CHECK_FALSE(view.Touches({0, 0, -30}, 1.0f));   // too far
    CHECK(view.Touches({0, 0, -20.5f}, 1.0f));      // partly too far
    CHECK_FALSE(view.Touches({10, 0, -5}, 1.0f));   // right
    CHECK_FALSE(view.Touches({-10, 0, -5}, 1.0f));  // left
    CHECK_FALSE(view.Touches({0, 10, -5}, 1.0f));   // above
    CHECK_FALSE(view.Touches({0, -10, -5}, 1.0f));  // below
    CHECK(view.Touches({5.5f, 0, -5}, 1.0f));       // partly outside
    CHECK(view.Touches({0, 0, 0}, 1.0f));           // around the camera
}

TEST_CASE("triangles face the same way as their normals") {
    MeshData mesh;
    AddBox(mesh, {1, 2, 3}, {2, 4, 6}, 1.0f, 1.0f);
    REQUIRE(mesh.indices.size() % 3 == 0);

    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const Vertex& a = mesh.vertices[mesh.indices[i]];
        const Vertex& b = mesh.vertices[mesh.indices[i + 1]];
        const Vertex& c = mesh.vertices[mesh.indices[i + 2]];
        const Vec3 facing = Normalize(Cross(b.position - a.position, c.position - a.position));
        CHECK(Dot(facing, a.normal) == doctest::Approx(1.0f));
        CHECK(Dot(facing, a.position - Vec3{1, 2, 3}) > 0.0f); // away from the middle
    }
}

TEST_CASE("large faces are cut into cells") {
    MeshData mesh;
    AddQuad(mesh, {}, {4, 0, 0}, {0, 2, 0}, 4, 2, {1, 1});
    CHECK(mesh.vertices.size() == 5 * 3);
    CHECK(mesh.indices.size() == 4 * 2 * 6);
}

TEST_CASE("each object gets the nearest lights that reach it") {
    std::vector<ActiveLight> lights;
    for (int i = 0; i < 20; ++i) {
        lights.push_back({.position = {static_cast<float>(20 - i), 0, 0}, .range = 15.5f});
    }
    lights.push_back({.directional = true, .position = {0, 1, 0}});

    const auto picked = PickLights(lights, {}, 0.5f);

    REQUIRE(picked.size() == kMaxLightsPerObject);
    CHECK(picked[0].directional);
    CHECK(picked[1].position.x == 1.0f);
    CHECK(picked[7].position.x == 7.0f);
    CHECK(PickLights({{.position = {17, 0, 0}, .range = 15.5f}}, {}, 0.5f).empty());
}
