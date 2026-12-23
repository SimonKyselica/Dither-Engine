#include "engine/animation.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "engine/log.h"

namespace engine {
namespace {

void Update(Animator& animator, const Skeleton& skeleton, const std::string& owner, float dt,
            float posesPerSecond) {
    AnimatorState& state = animator.state;
    const Animation* animation = skeleton.Find(animator.animation);
    const bool isNew = state.bones.size() != skeleton.bones.size() ||
                       state.joints.size() != skeleton.joints.size();
    const bool changed = animator.animation != state.playing;
    const bool starts = isNew || changed || state.started;
    if (starts) {
        if (changed && !state.started) {
            animator.time = 0.0f;
        }
        if (changed && !animation && !animator.animation.empty() && dt > 0.0f) {
            LogWarning(owner + ": the model has no animation called " + animator.animation + ".");
        }
        // Without time going on, nobody would see the end of the change.
        state.from = isNew || dt <= 0.0f ? std::vector<BonePlace>{} : state.bones;
        state.blended = 0.0f;
        state.playing = animator.animation;
        state.started = false;
    }

    animator.length = animation ? animation->length : 0.0f;
    state.previousTime = animator.time;
    animator.time += dt * std::max(animator.speed, 0.0f);
    if (animator.length <= 0.0f) {
        animator.time = 0.0f;
    } else if (!animator.loop) {
        animator.time = std::min(animator.time, animator.length);
    } else if (animator.time >= animator.length) {
        animator.time = std::fmod(animator.time, animator.length);
    }
    animator.finished = !animator.loop && animator.time >= animator.length;
    state.blended += dt;

    state.sincePose += dt;
    const float pause = posesPerSecond > 0.0f ? 1.0f / posesPerSecond : 0.0f;
    if (!starts && (dt <= 0.0f || state.sincePose < pause)) {
        return;
    }
    // Keep the rest, so that there are neither too many nor too few poses in the end.
    state.sincePose = pause > 0.0f && !starts ? std::fmod(state.sincePose, pause) : 0.0f;

    if (animation) {
        state.bones = PlacesAt(*animation, skeleton.bones.size(), animator.time);
    } else {
        state.bones.clear();
        for (const Bone& bone : skeleton.bones) {
            state.bones.push_back(bone.rest);
        }
    }
    if (!state.from.empty()) {
        if (state.blended < animator.blendTime) {
            const float share = state.blended / animator.blendTime;
            for (std::size_t i = 0; i < state.bones.size(); ++i) {
                state.bones[i] = Mix(state.from[i], state.bones[i], share);
            }
        } else {
            state.from.clear();
        }
    }
    state.joints = JointsFrom(skeleton, state.bones);
}

} // namespace

const Animation* Skeleton::Find(std::string_view name) const {
    const auto found = std::find_if(animations.begin(), animations.end(),
                                    [name](const Animation& a) { return a.name == name; });
    return found != animations.end() ? &*found : nullptr;
}

std::vector<BonePlace> PlacesAt(const Animation& animation, std::size_t bones, float time) {
    const std::size_t moments = bones > 0 ? animation.places.size() / bones : 0;
    if (moments == 0) {
        return std::vector<BonePlace>(bones);
    }
    const float last = static_cast<float>(moments - 1);
    const float at =
        animation.length > 0.0f ? std::clamp(time / animation.length, 0.0f, 1.0f) * last : 0.0f;
    const auto first = static_cast<std::size_t>(at);
    const std::size_t second = std::min(first + 1, moments - 1);
    const float share = at - static_cast<float>(first);
    std::vector<BonePlace> places(bones);
    for (std::size_t i = 0; i < bones; ++i) {
        places[i] =
            Mix(animation.places[first * bones + i], animation.places[second * bones + i], share);
    }
    return places;
}

std::vector<Matrix4> JointsFrom(const Skeleton& skeleton, const std::vector<BonePlace>& places) {
    std::vector<Matrix4> bones; // in the space of the model
    bones.reserve(skeleton.bones.size());
    for (std::size_t i = 0; i < skeleton.bones.size(); ++i) {
        const int parent = skeleton.bones[i].parent;
        const Matrix4 own = MatrixOf(places[i]);
        bones.push_back(parent < 0 ? own : bones[static_cast<std::size_t>(parent)] * own);
    }
    std::vector<Matrix4> joints;
    joints.reserve(skeleton.joints.size());
    for (const Joint& joint : skeleton.joints) {
        joints.push_back(bones[static_cast<std::size_t>(joint.bone)] * joint.toBone);
    }
    return joints;
}

const Skeleton* SkeletonOf(World& world, Entity entity, const SkeletonFinder& find) {
    if (const auto* object = world.TryGet<MeshRenderer>(entity);
        object && object->mesh != AssetId::None) {
        if (const Skeleton* skeleton = find(object->mesh)) {
            return skeleton;
        }
    }
    for (const Entity child : world.Children(entity)) {
        if (!world.TryGet<Animator>(child)) {
            if (const Skeleton* skeleton = SkeletonOf(world, child, find)) {
                return skeleton;
            }
        }
    }
    return nullptr;
}

void UpdateAnimations(World& world, const SkeletonFinder& find, float dt, float posesPerSecond) {
    for (auto [entity, animator] : world.View<Animator>().each()) {
        if (const Skeleton* skeleton = SkeletonOf(world, entity, find)) {
            Update(animator, *skeleton, world.Get<Name>(entity).value, dt, posesPerSecond);
        } else {
            animator.state = {};
        }
    }
}

const Animator* AnimatorAbove(World& world, Entity entity) {
    for (; world.IsValid(entity); entity = world.Parent(entity)) {
        if (const Animator* animator = world.TryGet<Animator>(entity)) {
            return animator;
        }
    }
    return nullptr;
}

} // namespace engine
