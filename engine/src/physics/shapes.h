#pragma once

#include <unordered_map>
#include <vector>

#include "physics/jolt.h"

#include "engine/components.h"
#include "engine/physics.h"

namespace engine {

using ShapeRef = JPH::RefConst<JPH::Shape>;

// The same place, apart from tiny errors. Calculating the same matrix in another way
// never gives exactly the same numbers.
bool NearlyEqual(const Matrix4& a, const Matrix4& b);

// Turns Colliders into shapes for Jolt. Objects that look the same share one.
class ShapeMaker {
public:
    explicit ShapeMaker(Physics::MeshReader readMesh) : readMesh_(std::move(readMesh)) {}

    // The placement says where the collider is, as seen from its body. `closed` asks
    // for a shape without holes and dents, which is all that can move or be a
    // trigger. Returns nullptr if there is nothing to collide with.
    ShapeRef Make(const Collider& collider, AssetId mesh, const Matrix4& placement, bool closed);

    void ForgetMeshes() { made_.clear(); }

private:
    struct Made {
        Matrix4 placement;
        bool closed = false;
        ShapeRef shape;
    };
    ShapeRef MakeFromMesh(AssetId mesh, const Matrix4& placement, bool closed) const;

    Physics::MeshReader readMesh_;
    std::unordered_map<AssetId, std::vector<Made>> made_;
};

// An upright capsule that stands on the origin, for characters.
ShapeRef StandingCapsule(float height, float radius);

} // namespace engine
