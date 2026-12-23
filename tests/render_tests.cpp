// Draws small scenes and checks the resulting pixels. This needs a graphics
// card, so it is a separate program that GitHub's builds leave out.

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "engine/renderer.h"
#include "raylib.h"

using namespace engine;

namespace {

using Rgb = std::tuple<int, int, int>;

constexpr int kWidth = 320;
constexpr int kHeight = 240;

struct Stage {
    World world;
    Renderer renderer;
    RenderSettings settings;
    CameraView camera;
    RenderStats stats;
    Picture picture;

    Stage() {
        settings.lowResolution = false;
        settings.vertexSnapping = false;
        settings.textureWarping = false;
        settings.colorReduction = false;
        settings.dithering = false;
        settings.smallTextures = false;
        settings.lighting = false;
        settings.fog = false;
        world.environment.skyColor = {0, 0, 0};
    }

    Entity Add(const MeshData& mesh, AssetId texture = AssetId::None) {
        const Entity entity = world.CreateEntity("Object");
        const AssetId id = Asset("mesh " + std::to_string(world.Roots().size()));
        REQUIRE(renderer.SetMesh(id, mesh));
        world.Add(entity, MeshRenderer{.mesh = id, .material = texture});
        return entity;
    }

    AssetId AddTexture(ImageData image) {
        const AssetId id = Asset("texture");
        renderer.SetTexture(id, std::move(image));
        return id;
    }

    ImageData Draw(int width = kWidth, int height = kHeight) {
        stats = renderer.Render(world, camera, settings, width, height, picture);
        return picture.Read();
    }
};

// The same mesh, but all corners follow one joint.
MeshData Hanging(MeshData mesh, std::uint16_t joint = 0) {
    mesh.joints.assign(mesh.vertices.size(), {.joints = {joint}, .shares = {1.0f}});
    return mesh;
}

// A flat rectangle facing the camera's starting direction.
MeshData Wall(float width, float height, float z, int cells = 1) {
    MeshData mesh;
    AddQuad(mesh, {-width / 2, -height / 2, z}, {width, 0, 0}, {0, height, 0}, cells, cells,
            {1, 1});
    return mesh;
}

Rgb At(const ImageData& image, int x, int y) {
    const std::uint8_t* p = image.At(x, y);
    return {p[0], p[1], p[2]};
}

std::set<Rgb> ColorsIn(const ImageData& image) {
    std::set<Rgb> colors;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            colors.insert(At(image, x, y));
        }
    }
    return colors;
}

ImageData MakeImage(int width, int height, const std::vector<std::array<int, 4>>& pixels) {
    ImageData image(width, height);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        for (std::size_t c = 0; c < 4; ++c) {
            image.pixels[i * 4 + c] = static_cast<std::uint8_t>(pixels[i][c]);
        }
    }
    return image;
}

constexpr Rgb kBlack{0, 0, 0};
constexpr Rgb kWhite{255, 255, 255};

} // namespace

TEST_CASE("the picture is the right way up and not mirrored") {
    Stage stage;
    const AssetId texture = stage.AddTexture(
        MakeImage(2, 2, {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}}));
    stage.Add(Wall(2, 2, -3), texture);
    const ImageData image = stage.Draw();

    CHECK(At(image, 140, 100) == Rgb{255, 0, 0});
    CHECK(At(image, 180, 100) == Rgb{0, 255, 0});
    CHECK(At(image, 140, 140) == Rgb{0, 0, 255});
    CHECK(At(image, 180, 140) == kWhite);
    CHECK(At(image, 5, 5) == kBlack);
}

TEST_CASE("surfaces are not drawn from behind") {
    Stage stage;
    stage.Add(Wall(2, 2, -3));
    CHECK(At(stage.Draw(), 160, 120) == kWhite);

    stage.camera = {.position = {0, 0, -6}, .yaw = 180.0f};
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
}

TEST_CASE("near objects hide far ones in either order") {
    Stage stage;
    const Entity front = stage.Add(Wall(1, 1, -2));
    const Entity back = stage.Add(Wall(4, 4, -5));
    stage.world.Get<MeshRenderer>(front).tint = {1, 0, 0};
    stage.world.Get<MeshRenderer>(back).tint = {0, 1, 0};
    const ImageData image = stage.Draw();
    CHECK(At(image, 160, 120) == Rgb{255, 0, 0});
    CHECK(At(image, 160, 40) == Rgb{0, 255, 0});
}

TEST_CASE("low resolution decides the size of the picture") {
    Stage stage;
    stage.settings.width = 256;
    stage.settings.height = 192;

    ImageData image = stage.Draw(1000, 750);
    CHECK(image.width == 1000);
    CHECK(image.height == 750);

    stage.settings.lowResolution = true;
    image = stage.Draw(1000, 750);
    CHECK(image.width == 256);
    CHECK(image.height == 192);
}

TEST_CASE("15-bit colour leaves 32 levels") {
    Stage stage;
    MeshData wall = Wall(10, 10, -3);
    for (Vertex& vertex : wall.vertices) {
        const float level = vertex.position.x > 0 ? 1.0f : 0.0f;
        vertex.color = {level, level, level};
    }
    stage.Add(wall);
    CHECK(ColorsIn(stage.Draw()).size() > 60);

    stage.settings.colorReduction = true;
    const auto colors = ColorsIn(stage.Draw());
    CHECK(colors.size() <= 32);
    CHECK(colors.size() > 8);
    for (const auto& [r, g, b] : colors) {
        const int level = static_cast<int>(std::lround(r * 31.0 / 255.0));
        CHECK(std::abs(r - static_cast<int>(std::lround(level * 255.0 / 31.0))) <= 1);
    }
}

TEST_CASE("dithering mixes the two nearest levels") {
    Stage stage;
    const Entity wall = stage.Add(Wall(20, 20, -3));
    stage.settings.colorReduction = true;
    const auto drawGray = [&](int value) {
        const float level = static_cast<float>(value) / 255.0f;
        stage.world.Get<MeshRenderer>(wall).tint = {level, level, level};
        return stage.Draw();
    };

    // 132 is exactly level 16 of 31, and 136 is halfway to level 17.
    CHECK(ColorsIn(drawGray(136)).size() == 1);
    stage.settings.dithering = true;
    CHECK(ColorsIn(drawGray(132)).size() == 1);
    const ImageData image = drawGray(136);
    CHECK(ColorsIn(image).size() == 2);

    // Halfway means half the pixels each, in every 4 x 4 block.
    int darker = 0;
    for (int y = 40; y < 44; ++y) {
        for (int x = 40; x < 44; ++x) {
            darker += std::get<0>(At(image, x, y)) < 136 ? 1 : 0;
        }
    }
    CHECK(darker == 8);
    CHECK(At(image, 10, 10) == At(image, 14, 10));
    CHECK(At(image, 10, 10) == At(image, 10, 14));
}

TEST_CASE("vertex snapping puts corners on low-resolution pixels") {
    // Draw at four times the low resolution. A snapped edge can then only be at
    // every fourth pixel.
    Stage stage;
    stage.Add(Wall(1.013f, 1.013f, -3));
    const auto leftEdge = [](const ImageData& image) {
        int x = 0;
        while (x < image.width && At(image, x, image.height / 2) == kBlack) {
            ++x;
        }
        return x;
    };

    int unsnappedOnGrid = 0;
    for (int step = 0; step < 12; ++step) {
        stage.camera.position.x = static_cast<float>(step) * 0.0031f;
        stage.settings.vertexSnapping = false;
        unsnappedOnGrid += leftEdge(stage.Draw(1280, 960)) % 4 == 0 ? 1 : 0;
        stage.settings.vertexSnapping = true;
        CHECK(leftEdge(stage.Draw(1280, 960)) % 4 == 0);
    }
    CHECK(unsnappedOnGrid < 8);
}

TEST_CASE("texture warping ignores depth") {
    // A floor leading away from the camera; its texture is white in the far half
    // and black in the near half. Halfway along the diagonal on the screen, a
    // warped texture is halfway too. The correct one is still in the near half,
    // because distant parts look smaller.
    Stage stage;
    stage.world.environment.skyColor = {1, 0, 0};
    const AssetId texture =
        stage.AddTexture(MakeImage(1, 2, {{255, 255, 255, 255}, {0, 0, 0, 255}}));
    MeshData floor;
    AddQuad(floor, {-1, 0, -2.5f}, {2, 0, 0}, {0, 0, -9.5f}, 1, 1, {1, 1});
    stage.Add(floor, texture);
    stage.camera.position = {0, 1, 0};

    const auto toScreen = [&](float x, float depth) {
        const float zoom = 1.0f / std::tan(30.0f * kDegreesToRadians);
        return Vec2{(1.0f + x / depth * zoom * kHeight / kWidth) * kWidth / 2.0f,
                    (1.0f + 1.0f / depth * zoom) * kHeight / 2.0f};
    };
    const Vec2 nearCorner = toScreen(-1, 2.5f);
    const Vec2 farCorner = toScreen(1, 12.0f);
    const auto along = [&](const ImageData& image, float t) {
        return At(image, static_cast<int>(std::lerp(nearCorner.x, farCorner.x, t)),
                  static_cast<int>(std::lerp(nearCorner.y, farCorner.y, t)));
    };

    ImageData image = stage.Draw();
    CHECK(along(image, 0.42f) == kBlack);
    CHECK(along(image, 0.58f) == kBlack);

    stage.settings.textureWarping = true;
    image = stage.Draw();
    CHECK(along(image, 0.42f) == kBlack);
    CHECK(along(image, 0.58f) == kWhite);
}

TEST_CASE("texture warping does not change surfaces that face the camera") {
    Stage stage;
    const AssetId texture =
        stage.AddTexture(MakeImage(2, 1, {{255, 255, 255, 255}, {90, 0, 0, 255}}));
    stage.Add(Wall(2, 2, -3), texture);
    const ImageData correct = stage.Draw();
    stage.settings.textureWarping = true;
    CHECK(stage.Draw().pixels == correct.pixels);
}

TEST_CASE("small textures limit the number of colours, and can be adjusted") {
    Stage stage;
    ImageData colorful(64, 64);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            std::uint8_t* pixel = colorful.At(x, y);
            pixel[0] = static_cast<std::uint8_t>(x * 4);
            pixel[1] = static_cast<std::uint8_t>(y * 4);
            pixel[2] = 128;
            pixel[3] = 255;
        }
    }
    stage.Add(Wall(20, 20, -3), stage.AddTexture(colorful));
    CHECK(ColorsIn(stage.Draw()).size() > 100);

    stage.settings.smallTextures = true;
    stage.settings.textureColors = 16;
    CHECK(ColorsIn(stage.Draw()).size() <= 16);
    stage.settings.textureColors = 4;
    CHECK(ColorsIn(stage.Draw()).size() <= 4);
    stage.settings.smallTextures = false;
    CHECK(ColorsIn(stage.Draw()).size() > 100);
}

TEST_CASE("see-through texture pixels show what is behind") {
    Stage stage;
    const AssetId fence =
        stage.AddTexture(MakeImage(2, 1, {{255, 0, 0, 255}, {255, 0, 0, 0}}));
    for (const bool small : {false, true}) {
        CAPTURE(small);
        stage.settings.smallTextures = small;
        if (!small) {
            stage.Add(Wall(2, 2, -3), fence);
            stage.world.Get<MeshRenderer>(stage.Add(Wall(6, 6, -5))).tint = {0, 0, 1};
        }
        const ImageData image = stage.Draw();
        CHECK(At(image, 140, 120) == Rgb{255, 0, 0});
        CHECK(At(image, 180, 120) == Rgb{0, 0, 255});
    }
}

TEST_CASE("fog fades to the sky colour and skips what is beyond") {
    Stage stage;
    stage.world.environment.skyColor = {0, 0, 1};
    stage.world.environment.fogStart = 5.0f;
    stage.world.environment.fogEnd = 15.0f;
    const Entity wall = stage.Add(Wall(60, 60, 0));
    const auto drawAt = [&](float distance) {
        stage.world.Get<engine::Transform>(wall).position.z = -distance;
        return At(stage.Draw(), 160, 120);
    };

    CHECK(drawAt(10) == kWhite);
    stage.settings.fog = true;
    CHECK(drawAt(4) == kWhite);
    const auto [r, g, b] = drawAt(10);
    CHECK(std::abs(r - 128) <= 2);
    CHECK(b == 255);
    CHECK(drawAt(14.99f) == Rgb{0, 0, 255});
    CHECK(stage.stats.drawn == 1);

    stage.world.Get<engine::Transform>(wall).scale = {0.01f, 0.01f, 0.01f};
    CHECK(drawAt(20) == Rgb{0, 0, 255});
    CHECK(stage.stats.drawn == 0);
    CHECK(stage.stats.skipped == 1);
}

TEST_CASE("point lights brighten nearby surfaces that face them") {
    Stage stage;
    stage.settings.lighting = true;
    stage.world.environment.ambientColor = {0.1f, 0.1f, 0.1f};
    const Entity wall = stage.Add(Wall(8, 8, -4, 16));
    const Entity lamp = stage.world.CreateEntity("Lamp");
    stage.world.Add(lamp, Light{.color = {1, 0, 0}, .intensity = 1.0f, .range = 4.0f});
    auto& position = stage.world.Get<engine::Transform>(lamp).position;

    position = {0, 0, -3};
    ImageData image = stage.Draw();
    const int middle = std::get<0>(At(image, 160, 120));
    const int side = std::get<0>(At(image, 40, 120));
    CHECK(middle > 120);
    CHECK(side < middle / 2);
    CHECK(std::get<1>(At(image, 160, 120)) == doctest::Approx(26).epsilon(0.05)); // ambient only

    position = {0, 0, -5}; // behind the wall
    CHECK(std::get<0>(At(stage.Draw(), 160, 120)) == doctest::Approx(26).epsilon(0.05));

    stage.world.Get<MeshRenderer>(wall).lit = false;
    CHECK(At(stage.Draw(), 160, 120) == kWhite);
}

TEST_CASE("directional lights shine along their own forward direction") {
    Stage stage;
    stage.settings.lighting = true;
    stage.world.environment.ambientColor = {0, 0, 0};
    stage.Add(Wall(8, 8, -4));
    const Entity sun = stage.world.CreateEntity("Sun");
    stage.world.Add(sun, Light{.type = Light::Type::Directional});

    CHECK(At(stage.Draw(), 160, 120) == kWhite); // shines along -Z, onto the wall
    stage.world.Get<engine::Transform>(sun).rotation.y = 180.0f;
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
}

TEST_CASE("lights and objects follow their parents") {
    Stage stage;
    const Entity wall = stage.Add(Wall(1, 1, 0));
    const Entity arm = stage.world.CreateEntity("Arm");
    stage.world.Get<engine::Transform>(arm).rotation.y = 90.0f; // +X now points along -Z
    stage.world.Get<engine::Transform>(wall) = {.position = {3, 0, 0}, .rotation = {0, -90, 0}};
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
    REQUIRE(stage.world.SetParent(wall, arm));
    CHECK(At(stage.Draw(), 160, 120) == kWhite);

    stage.settings.lighting = true;
    stage.world.environment.ambientColor = {0, 0, 0};
    const Entity lamp = stage.world.CreateEntity("Lamp");
    stage.world.Add(lamp, Light{.range = 2.0f});
    stage.world.Get<engine::Transform>(lamp).position = {2, 0, 0};
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
    REQUIRE(stage.world.SetParent(lamp, arm));
    CHECK(At(stage.Draw(), 160, 120) != kBlack);
}

TEST_CASE("the object that is visible at a point can be picked") {
    Stage stage;
    constexpr float kAspect = 320.0f / 240.0f;
    const auto pick = [&](Vec2 point) {
        return stage.renderer.Pick(stage.world, stage.camera, stage.settings, point, kAspect);
    };
    const Entity wall = stage.Add(Wall(8, 8, -6));
    MeshData box;
    AddBox(box, {}, {1, 1, 1}, 1, 1);
    const Entity crate = stage.Add(box);
    auto& transform = stage.world.Get<engine::Transform>(crate);
    transform.position = {-1, 0, -4};

    // Where the crate is on the picture, it must also be what is picked.
    stage.world.Get<MeshRenderer>(crate).tint = {1, 0, 0};
    const auto compare = [&] {
        const ImageData image = stage.Draw();
        int different = 0;
        int onEdge = 0;
        for (int y = 4; y < 240; y += 8) {
            for (int x = 4; x < 320; x += 8) {
                const Entity picked = pick({(static_cast<float>(x) + 0.5f) / 320.0f,
                                            (static_cast<float>(y) + 0.5f) / 240.0f})
                                          .entity;
                const Rgb seen = At(image, x, y);
                if (At(image, x - 1, y) != seen || At(image, x + 1, y) != seen ||
                    At(image, x, y - 1) != seen || At(image, x, y + 1) != seen) {
                    ++onEdge; // both answers are right here
                    continue;
                }
                const Entity expected = seen == kBlack ? kNoEntity
                                        : seen == kWhite ? wall
                                                         : crate;
                different += picked != expected;
            }
        }
        CHECK(onEdge < 60); // of 1200, so almost everything is compared
        return different;
    };
    CHECK(compare() == 0);
    transform.rotation = {30, 40, 50};
    transform.scale = {2, 0.5f, 1};
    CHECK(compare() == 0);
    transform.scale = {-2, 0.5f, 1}; // mirrored
    CHECK(compare() == 0);

    const PickedObject hit = pick({0.9f, 0.5f});
    CHECK(hit.entity == wall);
    CHECK(hit.position.z == doctest::Approx(-6.0f));

    // Nothing behind the camera or inside the fog.
    stage.world.Get<engine::Transform>(wall).position.z = 20;
    CHECK(pick({0.9f, 0.5f}).entity == kNoEntity);
    stage.world.Get<engine::Transform>(wall).position.z = 0;
    stage.settings.fog = true;
    stage.world.environment.fogEnd = 5;
    CHECK(pick({0.9f, 0.5f}).entity == kNoEntity);
}

TEST_CASE("meshes are drawn, clicked and measured in the pose of their bones") {
    Stage stage;
    const Entity wall = stage.Add(Hanging(Wall(1, 1, -3)));
    CHECK(At(stage.Draw(), 160, 120) == kWhite); // without an Animator, it stays in place

    // Far outside of the picture at first, so the pose must count for that too.
    stage.world.Get<engine::Transform>(wall).position = {50, 0, 0};
    const Entity top = stage.world.CreateEntity("Top");
    stage.world.SetParent(wall, top);
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
    CHECK(stage.stats.drawn == 0);
    auto& joints = stage.world.Add<Animator>(top).state.joints;
    joints = {ToMatrix({.position = {-50, 0, 0}})};
    CHECK(At(stage.Draw(), 160, 120) == kWhite);
    CHECK(stage.renderer.Pick(stage.world, stage.camera, stage.settings, {0.5f, 0.5f}, 4.0f / 3.0f).entity == wall);
    const auto bounds = stage.renderer.BoundsNow(stage.world, wall);
    REQUIRE(bounds);
    CHECK(bounds->low.x == doctest::Approx(-50.5f));
    CHECK(bounds->high.x == doctest::Approx(-49.5f));

    // Turned away, and then back in the pose of the file.
    joints = {ToMatrix({.position = {-50, 0, 0}, .rotation = {0, 180, 0}})};
    CHECK(At(stage.Draw(), 160, 120) == kBlack);
    stage.world.Get<engine::Transform>(wall).position = {};
    joints.clear();
    CHECK(At(stage.Draw(), 160, 120) == kWhite);
}

TEST_CASE("two copies of a character have poses of their own") {
    Stage stage;
    const Entity left = stage.Add(Hanging(Wall(1, 1, -3)));
    const Entity right = stage.world.CreateEntity("Right");
    stage.world.Add<MeshRenderer>(right) = stage.world.Get<MeshRenderer>(left);
    stage.world.Add<Animator>(left).state.joints = {ToMatrix({.position = {-1, 0, 0}})};
    stage.world.Add<Animator>(right).state.joints = {ToMatrix({.position = {1, 0, 0}})};
    const ImageData image = stage.Draw();
    CHECK(At(image, 91, 120) == kWhite);
    CHECK(At(image, 160, 120) == kBlack);
    CHECK(At(image, 229, 120) == kWhite);
}

TEST_CASE("light falls on the pose and not on the original shape") {
    Stage stage;
    stage.settings.lighting = true;
    stage.world.environment.ambientColor = {0, 0, 0};
    const Entity sun = stage.world.CreateEntity("Sun");
    stage.world.Add(sun, Light{.type = Light::Type::Directional, .intensity = 1.0f});
    const Entity wall = stage.Add(Hanging(Wall(1, 1, 0)));
    stage.world.Get<engine::Transform>(wall).position = {0, 0, -3};
    auto& joints = stage.world.Add<Animator>(wall).state.joints;
    joints = {Matrix4{}};
    const int straight = std::get<0>(At(stage.Draw(), 160, 120));
    joints = {ToMatrix({.rotation = {0, 60, 0}})};
    const int turned = std::get<0>(At(stage.Draw(), 160, 120));
    CHECK(straight > 200);
    CHECK(turned < straight - 60);
    CHECK(turned > 20);
}

TEST_CASE("a pose with too few joints is not used") {
    // For a moment, this happens when a model gets more bones while it is in use.
    Stage stage;
    const Entity wall = stage.Add(Hanging(Wall(1, 1, -3), 7));
    stage.world.Add<Animator>(wall).state.joints = {ToMatrix({.position = {50, 0, 0}})};
    CHECK(At(stage.Draw(), 160, 120) == kWhite);
}

TEST_CASE("two pictures of the same world stay independent") {
    Stage stage;
    stage.Add(Wall(1, 1, -3));
    Picture other;
    CHECK(other.Texture() == 0);
    stage.renderer.Render(stage.world, {.yaw = 180.0f}, stage.settings, 64, 48, other);
    CHECK(At(stage.Draw(), 160, 120) == kWhite);
    CHECK(other.Width() == 64);
    CHECK(At(other.Read(), 32, 24) == kBlack);
    CHECK(other.Texture() != stage.picture.Texture());
}

TEST_CASE("materials change how a surface is drawn") {
    Stage stage;
    const Entity back = stage.Add(Wall(20, 20, -9));
    stage.world.Get<MeshRenderer>(back).tint = {0, 0, 1};
    const Entity front = stage.Add(Wall(2, 2, -3));
    const AssetId look = Asset("look");
    stage.world.Get<MeshRenderer>(front).material = look;
    ImageData half(2, 1); // white on the left, see-through on the right
    half.pixels = {255, 255, 255, 255, 255, 0, 0, 0};
    engine::Material material{.texture = stage.AddTexture(half), .tint = {1, 0, 0}};
    const auto draw = [&] {
        stage.renderer.SetMaterial(look, material);
        const ImageData image = stage.Draw();
        return std::pair(At(image, 140, 120), At(image, 180, 120));
    };
    const Rgb blue{0, 0, 255};
    CHECK(draw() == std::pair(Rgb{255, 0, 0}, blue));
    material.blend = engine::Material::Blend::Solid;
    CHECK(draw() == std::pair(Rgb{255, 0, 0}, Rgb{255, 0, 0}));
    material.blend = engine::Material::Blend::Glass;
    material.opacity = 0.6f;
    CHECK(draw() == std::pair(Rgb{153, 0, 102}, blue));
    material.blend = engine::Material::Blend::Glow;
    CHECK(draw() == std::pair(Rgb{153, 0, 255}, blue));

    // In thick fog, a glow adds nothing.
    stage.settings.fog = true;
    stage.world.environment.fogStart = 0;
    stage.world.environment.fogEnd = 3.01f;
    stage.world.Remove<MeshRenderer>(back);
    CHECK(std::get<0>(draw().first) < 3);
}

TEST_CASE("glass is mixed from back to front, whatever the order") {
    Stage stage;
    const auto pane = [&](float z, Vec3 tint) {
        const Entity entity = stage.Add(Wall(4, 4, 0));
        stage.world.Get<engine::Transform>(entity).position.z = z;
        const AssetId id = Asset("pane " + std::to_string(z));
        stage.renderer.SetMaterial(id, {.tint = tint, .blend = engine::Material::Blend::Glass});
        stage.world.Get<MeshRenderer>(entity).material = id;
    };
    pane(-3, {1, 0, 0}); // the nearest is made first
    pane(-5, {0, 1, 0});
    const auto [r, g, b] = At(stage.Draw(), 160, 120);
    CHECK(r == doctest::Approx(128).epsilon(0.02));
    CHECK(g == doctest::Approx(64).epsilon(0.03));
}

TEST_CASE("two-sided and mirrored surfaces are drawn and lit correctly") {
    Stage stage;
    stage.settings.lighting = true;
    stage.world.environment.ambientColor = {};
    const Entity wall = stage.Add(Wall(4, 4, 0));
    auto& transform = stage.world.Get<engine::Transform>(wall);
    transform.position.z = -4;
    const Entity lamp = stage.world.CreateEntity("Lamp"); // on the camera's side
    stage.world.Add(lamp, Light{.intensity = 0.5f, .range = 1000.0f});
    const auto brightness = [&] { return std::get<0>(At(stage.Draw(), 160, 120)); };
    const auto pickable = [&] {
        return stage.renderer
                   .Pick(stage.world, stage.camera, stage.settings, {0.5f, 0.5f}, 4.0f / 3.0f)
                   .entity == wall;
    };
    const int normal = brightness();
    CHECK(normal > 100);
    CHECK(pickable());

    // A mirrored object looks like its reflection, and not inside out.
    transform.scale.x = -1;
    CHECK(brightness() == doctest::Approx(normal).epsilon(0.02));
    CHECK(pickable());
    transform.scale.x = 1;

    transform.rotation.y = 180; // now we look at the back
    CHECK(brightness() == 0);
    CHECK_FALSE(pickable());
    stage.renderer.SetMaterial(Asset("both"), {.twoSided = true});
    stage.world.Get<MeshRenderer>(wall).material = Asset("both");
    CHECK(brightness() == doctest::Approx(normal).epsilon(0.02));
    CHECK(pickable());
    // The light must not shine through to the other side.
    stage.world.Get<engine::Transform>(lamp).position.z = -8;
    CHECK(brightness() == 0);
}

TEST_CASE("every part of a mesh has its own material") {
    Stage stage;
    const Entity entity = stage.world.CreateEntity("Two parts");
    MeshData left = Wall(1, 1, -3);
    MeshData right = left;
    for (Vertex& vertex : left.vertices) {
        vertex.position.x -= 1;
    }
    for (Vertex& vertex : right.vertices) {
        vertex.position.x += 1;
    }
    stage.renderer.SetMaterial(Asset("red"), {.tint = {1, 0, 0}});
    stage.renderer.SetMaterial(Asset("green"), {.tint = {0, 1, 0}});
    REQUIRE(stage.renderer.SetMesh(Asset("pair"), {{left, Asset("red")}, {right, Asset("green")}}));
    stage.world.Add(entity, MeshRenderer{.mesh = Asset("pair")});
    CHECK(At(stage.Draw(), 90, 120) == Rgb{255, 0, 0});
    CHECK(At(stage.Draw(), 230, 120) == Rgb{0, 255, 0});
    CHECK(stage.renderer.MeshBounds(Asset("pair"))->low.x == -1.5f);
    CHECK(stage.stats.triangles == 4);

    stage.world.Get<MeshRenderer>(entity).material = Asset("green"); // for all parts
    CHECK(At(stage.Draw(), 90, 120) == Rgb{0, 255, 0});
    stage.renderer.RemoveMesh(Asset("pair"));
    CHECK(At(stage.Draw(), 90, 120) == kBlack);
}

TEST_CASE("missing assets are easy to notice and do not crash") {
    Stage stage;
    const Entity wall = stage.Add(Wall(2, 2, -3), Asset("tests/never loaded"));
    const auto colors = ColorsIn(stage.Draw());
    CHECK(colors == std::set<Rgb>{kBlack, {255, 0, 255}});

    stage.world.Get<MeshRenderer>(wall).mesh = Asset("tests/also never loaded");
    CHECK(ColorsIn(stage.Draw()) == std::set<Rgb>{kBlack});
    CHECK_FALSE(stage.renderer.HasMesh(Asset("tests/also never loaded")));
}

TEST_CASE("assets can be replaced while they are in use") {
    Stage stage;
    const AssetId texture = stage.AddTexture(MakeImage(1, 1, {{255, 0, 0, 255}}));
    const Entity wall = stage.Add(Wall(2, 2, -3), texture);
    for (const bool small : {false, true}) {
        CAPTURE(small);
        stage.settings.smallTextures = small;
        stage.AddTexture(MakeImage(1, 1, {{255, 0, 0, 255}}));
        CHECK(At(stage.Draw(), 160, 120) == Rgb{255, 0, 0});
        stage.AddTexture(MakeImage(1, 1, {{0, 255, 0, 255}}));
        CHECK(At(stage.Draw(), 160, 120) == Rgb{0, 255, 0});
    }
    CHECK(At(stage.Draw(), 20, 120) == kBlack);
    REQUIRE(stage.renderer.SetMesh(stage.world.Get<MeshRenderer>(wall).mesh, Wall(20, 20, -3)));
    CHECK(At(stage.Draw(), 20, 120) == Rgb{0, 255, 0});
}

TEST_CASE("bad meshes are refused") {
    Stage stage;
    CHECK_FALSE(stage.renderer.SetMesh(Asset("empty"), MeshData{}));
    MeshData huge;
    huge.vertices.resize(65537);
    huge.indices = {0, 1, 2};
    CHECK_FALSE(stage.renderer.SetMesh(Asset("huge"), huge));
    CHECK_FALSE(stage.renderer.SetMesh(AssetId::None, Wall(1, 1, 0)));
}

int main(int argc, char** argv) {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(320, 240, "render tests");
    if (!IsWindowReady()) {
        return 1;
    }
    const int result = doctest::Context(argc, argv).run();
    CloseWindow();
    return result;
}
