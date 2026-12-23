// Moves models that were really exported by Blender. tests/assets/make_animations.py
// makes them, and says where everything is.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/animation.h"
#include "engine/log.h"
#include "engine/model.h"

using namespace engine;

namespace {

using Box = std::pair<Vec3, Vec3>;

void CheckNear(Vec3 a, Vec3 b) {
    CAPTURE(a.x);
    CAPTURE(a.y);
    CAPTURE(a.z);
    CHECK(Length(a - b) < 0.01f);
}

void CheckBox(const Box& box, Vec3 low, Vec3 high) {
    CheckNear(box.first, low);
    CheckNear(box.second, high);
}

// A model with its Animator, in the world that the importer made.
struct Moving {
    Model model;
    Entity top = kNoEntity;

    explicit Moving(const std::string& file, ModelSettings settings = {.longestEdge = 0.0f})
        : model(LoadModel(TEST_ASSETS, file, settings)) {
        REQUIRE_MESSAGE(model.error.empty(), model.error);
        for (const std::string& warning : model.warnings) {
            FAIL_CHECK(warning);
        }
        REQUIRE(model.world->Roots().size() == 1);
        top = model.world->Roots()[0];
        REQUIRE(model.world->TryGet<Animator>(top));
    }

    Animator& animator() { return model.world->Get<Animator>(top); }

    void Update(float dt, float posesPerSecond = 0.0f) {
        UpdateAnimations(
            *model.world, [this](AssetId) { return &model.skeleton; }, dt, posesPerSecond);
    }

    // Shows one moment, without blending.
    void Show(const std::string& animation, float time) {
        animator().state = {};
        animator().animation = animation;
        animator().state.playing = animation;
        animator().time = time;
        animator().loop = false; // the end of a loop would be its beginning
        Update(0.0f);
    }

    // The box around an object in the world, the way it is now.
    Box BoxOf(const std::string& object) {
        World& world = *model.world;
        const Entity entity = world.Find(object);
        REQUIRE_MESSAGE(world.IsValid(entity), "no object called ", object);
        const AssetId id = world.Get<MeshRenderer>(entity).mesh;
        const auto mesh = std::find_if(model.meshes.begin(), model.meshes.end(),
                                       [&](const auto& m) { return m.id == id; });
        REQUIRE(mesh != model.meshes.end());
        const Matrix4 matrix = world.WorldMatrix(entity);
        const std::vector<Matrix4>& joints = AnimatorAbove(world, entity)->state.joints;
        Vec3 low{1e9f, 1e9f, 1e9f};
        Vec3 high = low * -1.0f;
        for (const MeshPart& part : mesh->parts) {
            for (std::size_t i = 0; i < part.data.vertices.size(); ++i) {
                const Vec3 corner = part.data.vertices[i].position;
                Vec3 p = part.data.joints.empty() ? corner : Vec3{};
                for (std::size_t n = 0; n < 4 && !part.data.joints.empty(); ++n) {
                    const JointShares& shares = part.data.joints[i];
                    if (shares.shares[n] > 0.0f) {
                        p += joints.at(shares.joints[n]).Point(corner) * shares.shares[n];
                    }
                }
                p = matrix.Point(p);
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
        }
        return {low, high};
    }
};

struct WarningCatcher {
    int count = 0;
    std::string last;
    WarningCatcher() {
        SetLogHandler([this](LogLevel, const std::string& text) {
            ++count;
            last = text;
        });
    }
    ~WarningCatcher() { SetLogHandler(nullptr); }
};

} // namespace

TEST_CASE("bones, and objects that hang on them, move like in Blender") {
    Moving crane("crane.glb");
    const Skeleton& skeleton = crane.model.skeleton;
    REQUIRE(skeleton.animations.size() == 2);
    REQUIRE(skeleton.Find("Bend"));
    REQUIRE(skeleton.Find("Idle"));
    CHECK_FALSE(skeleton.Find("bend"));
    CHECK(skeleton.Find("Bend")->length == doctest::Approx(1.0f));
    CHECK(skeleton.Find("Idle")->length == doctest::Approx(2.0f));
    CHECK(crane.animator().animation == "Idle"); // the one that suits a new object best

    SUBCASE("at the beginning, everything is as in the file") {
        crane.Show("Bend", 0.0f);
        CheckBox(crane.BoxOf("Hook"), {1.9f, 2.0f, -0.1f}, {2.1f, 2.5f, 0.1f});
        CheckBox(crane.BoxOf("Sleeve"), {1.8f, 0.0f, -0.2f}, {2.2f, 2.0f, 0.2f});
        CheckBox(crane.BoxOf("Stand"), {1.5f, -0.2f, -0.5f}, {2.5f, 0.0f, 0.5f});
    }
    SUBCASE("without an animation, too") {
        crane.Show("", 0.0f);
        CheckBox(crane.BoxOf("Hook"), {1.9f, 2.0f, -0.1f}, {2.1f, 2.5f, 0.1f});
    }
    SUBCASE("the second bone turns by 90 degrees around its lower end") {
        crane.Show("Bend", 1.0f);
        CheckBox(crane.BoxOf("Hook"), {3.0f, 0.9f, -0.1f}, {3.5f, 1.1f, 0.1f});
        // The lower corners of the sleeve stay. The upper ones are 1 unit to the side.
        CheckBox(crane.BoxOf("Sleeve"), {1.8f, 0.0f, -0.2f}, {3.0f, 1.2f, 0.2f});
        CheckBox(crane.BoxOf("Stand"), {1.5f, -0.2f, -0.5f}, {2.5f, 0.0f, 0.5f});
    }
    SUBCASE("half of the way is 45 degrees, because Blender's curve is symmetric") {
        crane.Show("Bend", 0.5f);
        const auto [low, high] = crane.BoxOf("Hook");
        const float diagonal = std::sqrt(0.5f);
        CheckNear((low + high) * 0.5f, {2.0f + 1.25f * diagonal, 1.0f + 1.25f * diagonal, 0.0f});
    }
    SUBCASE("the second bone follows the first one") {
        crane.Show("Idle", 1.0f);
        const auto [low, high] = crane.BoxOf("Hook");
        const Vec3 center = (low + high) * 0.5f;
        CHECK(std::abs(center.x - 2.0f) == doctest::Approx(2.25f * std::sin(0.34907f)).epsilon(0.01));
        CHECK(center.y == doctest::Approx(2.25f * std::cos(0.34907f)).epsilon(0.01));
    }
}

TEST_CASE("size and direction of a moving model can be changed") {
    Moving crane("crane.glb", {.scale = 2.0f, .turn = 180.0f, .longestEdge = 0.0f});
    crane.Show("Bend", 1.0f);
    CheckBox(crane.BoxOf("Hook"), {-7.0f, 1.8f, -0.2f}, {-6.0f, 2.2f, 0.2f});
    CheckBox(crane.BoxOf("Stand"), {-5.0f, -0.4f, -1.0f}, {-3.0f, 0.0f, 1.0f});
}

TEST_CASE("whole objects can move without any bones") {
    Moving gate("gate.glb");
    REQUIRE(gate.model.skeleton.animations.size() == 1);
    const std::string open = gate.model.skeleton.animations[0].name;
    CHECK(gate.animator().animation == open);
    CHECK(gate.model.skeleton.animations[0].length == doctest::Approx(1.0f));

    gate.Show(open, 0.0f);
    CheckBox(gate.BoxOf("Gate"), {0.0f, 1.0f, -0.1f}, {2.0f, 3.0f, 0.1f});
    CheckBox(gate.BoxOf("Sign"), {0.5f, 1.5f, 0.1f}, {1.5f, 2.0f, 0.2f});
    // Halfway it is 2 units higher, and has turned by 90 degrees in one step.
    gate.Show(open, 0.5f);
    CheckBox(gate.BoxOf("Gate"), {-0.1f, 3.0f, -2.0f}, {0.1f, 5.0f, 0.0f});
    CheckBox(gate.BoxOf("Sign"), {0.1f, 3.5f, -1.5f}, {0.2f, 4.0f, -0.5f});
    CheckBox(gate.BoxOf("Frame"), {-0.5f, 0.0f, -0.2f}, {0.0f, 4.0f, 0.2f});
    // A quarter: halfway up on a smooth curve, and not turned yet.
    gate.Show(open, 0.25f);
    CheckBox(gate.BoxOf("Gate"), {0.0f, 2.0f, -0.1f}, {2.0f, 4.0f, 0.1f});
}

TEST_CASE("models without animations stay as simple as before") {
    const Model room = LoadModel(TEST_ASSETS, "room.glb", {});
    CHECK(room.skeleton.bones.empty());
    CHECK_FALSE(room.world->TryGet<Animator>(room.world->Roots()[0]));
    for (const Model::Mesh& mesh : room.meshes) {
        for (const MeshPart& part : mesh.parts) {
            CHECK(part.data.joints.empty());
        }
    }
}

TEST_CASE("an Animator plays, repeats and stops") {
    Moving crane("crane.glb");
    Animator& animator = crane.animator();
    animator.Play("Bend"); // that also makes it repeat
    crane.Update(0.25f);
    CHECK(animator.length == doctest::Approx(1.0f));
    CHECK(animator.time == doctest::Approx(0.25f));

    SUBCASE("looping") {
        for (int i = 0; i < 4; ++i) {
            crane.Update(0.25f);
        }
        CHECK(animator.time == doctest::Approx(0.25f));
        CHECK_FALSE(animator.finished);
        animator.speed = 2.0f;
        crane.Update(0.25f);
        CHECK(animator.time == doctest::Approx(0.75f));
        animator.Play("Bend"); // plays already
        CHECK(animator.time == doctest::Approx(0.75f));
    }
    SUBCASE("only once") {
        animator.Play("Idle", false);
        CHECK(animator.time == 0.0f);
        for (int i = 0; i < 12; ++i) {
            crane.Update(0.25f);
            CHECK(animator.finished == (i >= 7));
        }
        CHECK(animator.time == doctest::Approx(2.0f));
        animator.Play("Idle", false); // scripts do this in every frame
        crane.Update(0.25f);
        CHECK(animator.finished);
        CHECK(animator.time == doctest::Approx(2.0f));
        animator.Restart("Idle", false);
        CHECK_FALSE(animator.finished);
        CHECK(animator.time == 0.0f);
    }
    SUBCASE("a name that does not exist") {
        const WarningCatcher warnings;
        animator.Play("Dance");
        crane.Update(0.1f);
        crane.Update(0.1f);
        CHECK(warnings.count == 1);
        CHECK(warnings.last.find("Dance") != std::string::npos);
        animator.blendTime = 0.0f;
        crane.Update(0.1f);
        CheckBox(crane.BoxOf("Hook"), {1.9f, 2.0f, -0.1f}, {2.1f, 2.5f, 0.1f});
    }
}

TEST_CASE("a moment of an animation is passed exactly once per round") {
    Moving crane("crane.glb");
    Animator& animator = crane.animator();
    for (const float dt : {1.0f / 60.0f, 1.0f / 7.0f, 0.3f}) {
        CAPTURE(dt);
        animator = {};
        animator.Play("Bend");
        int start = 0;
        int middle = 0;
        const int frames = static_cast<int>(std::lround(10.0f / dt));
        for (int i = 0; i < frames; ++i) {
            crane.Update(dt);
            start += animator.Passed(0.0f);
            middle += animator.Passed(0.5f);
        }
        CHECK(std::abs(start - 10) <= 1);
        CHECK(middle == 10);
    }
    // Before the first update, nothing has been passed yet.
    animator.Play("Idle");
    CHECK_FALSE(animator.Passed(0.0f));
}

TEST_CASE("one animation moves over into the next one") {
    Moving crane("crane.glb");
    Animator& animator = crane.animator();
    animator.blendTime = 0.5f;
    animator.Play("Bend", false);
    crane.Update(1.0f); // the first one starts at once
    CheckBox(crane.BoxOf("Hook"), {3.0f, 0.9f, -0.1f}, {3.5f, 1.1f, 0.1f});

    animator.animation = ""; // back to the beginning; changing the name is enough
    const auto height = [&] {
        const auto [low, high] = crane.BoxOf("Hook");
        return (low.y + high.y) * 0.5f;
    };
    crane.Update(0.25f);
    CHECK(height() == doctest::Approx(1.0f + 1.25f * std::sqrt(0.5f)).epsilon(0.01));
    // A new change starts from where the bones are now, so nothing jumps.
    animator.Play("Bend", false);
    animator.speed = 0.0f;
    const float before = height();
    crane.Update(0.01f);
    CHECK(height() == doctest::Approx(before).epsilon(0.02));
    crane.Update(0.5f);
    CHECK(height() == doctest::Approx(2.25f).epsilon(0.01));
}

TEST_CASE("choppy animation has fewer poses, but does not take longer") {
    Moving crane("crane.glb");
    Animator& animator = crane.animator();
    animator.animation = "Idle";
    int poses = 0;
    std::vector<Matrix4> last;
    for (int frame = 0; frame < 120; ++frame) {
        crane.Update(1.0f / 60.0f, 15.0f);
        const std::vector<Matrix4>& now = animator.state.joints;
        const bool same = last.size() == now.size() &&
                          std::equal(now.begin(), now.end(), last.begin(),
                                     [](const Matrix4& a, const Matrix4& b) {
                                         return Length(a.axes[0] - b.axes[0]) == 0.0f &&
                                                Length(a.origin - b.origin) == 0.0f;
                                     });
        poses += same ? 0 : 1;
        last = now;
    }
    CHECK(poses >= 28);
    CHECK(poses <= 32);
    CHECK(std::min(animator.time, 2.0f - animator.time) < 0.01f);
}

TEST_CASE("the nearest Animator above moves a mesh") {
    World world;
    const Entity top = world.CreateEntity("Top");
    const Entity child = world.CreateEntity("Child", top);
    const Entity other = world.CreateEntity("Other");
    CHECK(AnimatorAbove(world, child) == nullptr);
    world.Add<Animator>(top);
    CHECK(AnimatorAbove(world, child) == &world.Get<Animator>(top));
    world.Add<Animator>(child);
    CHECK(AnimatorAbove(world, child) == &world.Get<Animator>(child));
    CHECK(AnimatorAbove(world, other) == nullptr);
}
