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

TEST_CASE("a matrix can be undone") {
    const Matrix4 matrix = ToMatrix(
        {.position = {1, -2, 3}, .rotation = {20, 130, -75}, .scale = {2, 0.5f, -3}});
    const auto inverse = Inverse(matrix);
    REQUIRE(inverse.has_value());
    CheckNear(inverse->Point(matrix.Point({4, 5, 6})), {4, 5, 6});
    CheckNear((*inverse * matrix).axes[1], {0, 1, 0});
    CHECK_FALSE(Inverse(ToMatrix({.scale = {1, 0, 1}})).has_value());
}

TEST_CASE("angles survive the way through a matrix") {
    for (float x = -170.0f; x <= 180.0f; x += 10.0f) {
        for (float y = -170.0f; y <= 180.0f; y += 35.0f) {
            for (float z = -170.0f; z <= 180.0f; z += 35.0f) {
                CAPTURE(x);
                CAPTURE(y);
                CAPTURE(z);
                const Transform before{.rotation = {x, y, z}, .scale = {1, 2, 3}};
                const Transform after = ToTransform(ToMatrix(before));
                // The numbers may differ, but the result must be the same.
                for (int axis = 0; axis < 3; ++axis) {
                    const Vec3 a = ToMatrix(before).axes[axis];
                    const Vec3 b = ToMatrix(after).axes[axis];
                    CHECK(Length(a - b) < 0.002f);
                }
                if (std::abs(std::abs(x) - 90.0f) > 1.0f) {
                    // With a hint, even the numbers stay the same.
                    const Vec3 same = RotationOf(ToMatrix(before), {x + 5, y - 5, z + 5});
                    CHECK(Length(same - before.rotation) < 0.05f);
                }
            }
        }
    }
    // More than one full turn stays more than one full turn.
    CheckNear(RotationOf(ToMatrix({.rotation = {0, 725, 0}}), {0, 720, 0}), {0, 725, 0});
}

TEST_CASE("the camera looks through every point of the picture") {
    CameraView camera{.position = {5, 5, 5}, .yaw = 90.0f, .fieldOfView = 90.0f};
    CheckNear(camera.DirectionThrough({0.5f, 0.5f}, 2.0f), {-1, 0, 0});
    CheckNear(camera.DirectionThrough({0.0f, 0.0f}, 2.0f), {-1, 1, 2}); // top left
    CheckNear(camera.DirectionThrough({1.0f, 1.0f}, 2.0f), {-1, -1, -2});

    camera = {.roll = 90.0f}; // lying on its left side
    CheckNear(camera.Up(), {-1, 0, 0});
    CheckNear(camera.Forward(), {0, 0, -1});
}

TEST_CASE("the game is seen through the first camera, wherever it hangs") {
    World world;
    CHECK(FindCamera(world) == kNoEntity);
    const Entity head = world.CreateEntity("Head");
    const Entity eye = world.CreateEntity("Eye", head);
    world.Add(eye, Camera{.fieldOfView = 75.0f});
    world.Add<Camera>(world.CreateEntity("Another"));
    REQUIRE(FindCamera(world) == eye);

    world.Get<Transform>(head) = {.position = {0, 2, 0}, .rotation = {0, 90, 0}};
    world.Get<Transform>(eye) = {.position = {0, 0, -1}, .rotation = {-30, 0, 0}};
    const CameraView view = ViewFrom(world, eye);
    CheckNear(view.position, {-1, 2, 0});
    CHECK(view.yaw == doctest::Approx(90.0f));
    CHECK(view.pitch == doctest::Approx(-30.0f));
    CHECK(view.fieldOfView == 75.0f);
}

TEST_CASE("round shapes are closed and face outwards") {
    MeshData sphere;
    AddSphere(sphere, {1, 2, 3}, 2.0f, 12, 8);
    MeshData cylinder;
    AddCylinder(cylinder, {1, 2, 3}, 2.0f, 4.0f, 12);
    for (const MeshData* mesh : {&sphere, &cylinder}) {
        float volume = 0.0f;
        for (std::size_t i = 0; i < mesh->indices.size(); i += 3) {
            const Vertex& a = mesh->vertices[mesh->indices[i]];
            const Vertex& b = mesh->vertices[mesh->indices[i + 1]];
            const Vertex& c = mesh->vertices[mesh->indices[i + 2]];
            const Vec3 facing = Cross(b.position - a.position, c.position - a.position);
            CHECK(Length(facing) > 0.001f); // every triangle has a size
            CHECK(Dot(facing, a.position - Vec3{1, 2, 3}) > 0.0f);
            CHECK(Dot(facing, a.normal) > 0.0f);
            volume += Dot(a.position, Cross(b.position, c.position)) / 6.0f;
        }
        // Holes or wrong directions would change the volume. Few sides make it
        // a little smaller than a perfectly round shape.
        const float perfect = mesh == &sphere ? 4.0f / 3.0f * kPi * 8.0f : kPi * 4.0f * 4.0f;
        CHECK(volume < perfect);
        CHECK(volume > perfect * 0.87f);
    }
}
