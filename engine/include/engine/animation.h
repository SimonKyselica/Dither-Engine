#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/pose.h"
#include "engine/world.h"

namespace engine {

// Something that moves in a model: a bone, or a whole object that has an animation.
struct Bone {
    std::string name;
    int parent = -1; // position in the list; parents come before their children
    BonePlace rest;  // where it is without any animation
};

// Connects a mesh with a bone. A corner of the mesh knows which joints it follows.
struct Joint {
    int bone = 0;
    Matrix4 toBone; // from the space of the mesh to the space of the bone
};

// One animation. It has the places of all bones at evenly spaced moments, first all of
// the first moment, then all of the second one, and so on.
struct Animation {
    std::string name;
    float length = 0.0f; // seconds
    std::vector<BonePlace> places;
};

// Everything that is needed to move the meshes of one model.
struct Skeleton {
    std::vector<Bone> bones;
    std::vector<Joint> joints;
    std::vector<Animation> animations;

    // Returns nullptr when there is no such animation.
    ENGINE_API const Animation* Find(std::string_view name) const;
};

// Where the bones are at one moment of an animation, from 0 to its length.
ENGINE_API std::vector<BonePlace> PlacesAt(const Animation& animation, std::size_t bones,
                                           float time);

// How each joint moves the corners of the meshes, when the bones are at these places.
ENGINE_API std::vector<Matrix4> JointsFrom(const Skeleton& skeleton,
                                           const std::vector<BonePlace>& places);

// Returns the skeleton that a mesh belongs to, or nullptr if it has none. That is
// AssetLibrary::FindSkeleton.
using SkeletonFinder = std::function<const Skeleton*(AssetId mesh)>;

// The skeleton that an Animator on this entity moves, or nullptr.
ENGINE_API const Skeleton* SkeletonOf(World& world, Entity entity, const SkeletonFinder& find);

// Moves the bones of everything with an Animator. Call this once per frame, after the
// scripts. The bones change only `posesPerSecond` times, or every time if that is 0. A
// `dt` of 0 shows changes without letting the time go on.
ENGINE_API void UpdateAnimations(World& world, const SkeletonFinder& find, float dt,
                                 float posesPerSecond = 0.0f);

// The Animator that moves the meshes of an entity: its own or the one of the nearest
// parent, or nullptr.
ENGINE_API const Animator* AnimatorAbove(World& world, Entity entity);

} // namespace engine
