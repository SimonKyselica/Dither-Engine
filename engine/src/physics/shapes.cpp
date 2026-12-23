#include "physics/shapes.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include "engine/log.h"

namespace engine {
namespace {

// Jolt cannot work with something that has no thickness at all.
constexpr float kThinnest = 0.01f;

// A closed shape can have 256 corners. A larger tolerance leaves out more of them.
constexpr float kHullTolerances[] = {0.001f, 0.01f, 0.05f};

ShapeRef Place(JPH::Vec3Arg position, JPH::QuatArg rotation, const JPH::Shape* shape) {
    if (position.IsNearZero() && rotation.IsClose(JPH::Quat::sIdentity())) {
        return shape;
    }
    return new JPH::RotatedTranslatedShape(position, rotation, shape);
}

ShapeRef MakeBox(JPH::Vec3Arg halfSize) {
    return new JPH::BoxShape(JPH::Vec3::sMax(halfSize, JPH::Vec3::sReplicate(kThinnest)));
}

// The shape you would get by wrapping the triangles in paper.
ShapeRef WrapInPaper(const std::vector<Vec3>& corners) {
    JPH::Array<JPH::Vec3> points;
    JPH::Vec3 low = JPH::Vec3::sReplicate(FLT_MAX);
    JPH::Vec3 high = JPH::Vec3::sReplicate(-FLT_MAX);
    for (const Vec3& corner : corners) {
        points.push_back(ToJolt(corner));
        low = JPH::Vec3::sMin(low, points.back());
        high = JPH::Vec3::sMax(high, points.back());
    }
    const JPH::Vec3 size = high - low;
    if (size.ReduceMin() >= kThinnest) {
        JPH::ConvexHullShapeSettings settings(points);
        settings.SetEmbedded(); // it is not on the heap, so Jolt must not delete it
        for (const float tolerance : kHullTolerances) {
            settings.mHullTolerance = tolerance;
            settings.ClearCachedResult();
            if (const auto result = settings.Create(); result.IsValid()) {
                return result.Get();
            }
        }
    }
    // Flat, or far too detailed. A box is the next best thing.
    return Place((low + high) * 0.5f, JPH::Quat::sIdentity(), MakeBox(size * 0.5f));
}

} // namespace

Pose PoseOf(const Matrix4& matrix) {
    // Stretched parents can push the axes out of their right angles.
    const Vec3 z = Normalize(matrix.axes[2]);
    const Vec3 x = Normalize(matrix.axes[0] - z * Dot(matrix.axes[0], z));
    if (Length(x) < 0.5f || Length(z) < 0.5f) {
        return {ToJolt(matrix.origin), JPH::Quat::sIdentity()}; // squashed flat
    }
    const Vec3 y = Cross(z, x);
    const JPH::Mat44 rotation(JPH::Vec4(ToJolt(x), 0.0f), JPH::Vec4(ToJolt(y), 0.0f),
                              JPH::Vec4(ToJolt(z), 0.0f), JPH::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    return {ToJolt(matrix.origin), rotation.GetQuaternion().Normalized()};
}

Matrix4 ToMatrix(const Pose& pose) {
    return {{FromJolt(pose.rotation.RotateAxisX()), FromJolt(pose.rotation.RotateAxisY()),
             FromJolt(pose.rotation.RotateAxisZ())},
            FromJolt(pose.position)};
}

Matrix4 RelativeTo(const Pose& pose, const Matrix4& matrix) {
    // A pose can always be undone: nothing in it is squashed flat.
    return Inverse(ToMatrix(pose)).value_or(Matrix4{}) * matrix;
}

bool NearlyEqual(const Matrix4& a, const Matrix4& b) {
    const auto near = [](Vec3 p, Vec3 q) {
        constexpr float kError = 1e-4f;
        const float size = 1.0f + std::abs(p.x) + std::abs(p.y) + std::abs(p.z);
        return Length(p - q) < kError * size;
    };
    return near(a.origin, b.origin) && near(a.axes[0], b.axes[0]) && near(a.axes[1], b.axes[1]) &&
           near(a.axes[2], b.axes[2]);
}

ShapeRef ShapeMaker::Make(const Collider& collider, AssetId mesh, const Matrix4& placement,
                          bool closed) {
    if (collider.shape == Collider::Shape::Mesh) {
        if (mesh == AssetId::None || !readMesh_) {
            return nullptr;
        }
        std::vector<Made>& made = made_[mesh];
        for (const Made& other : made) {
            if (other.closed == closed && NearlyEqual(other.placement, placement)) {
                return other.shape;
            }
        }
        made.push_back({placement, closed, MakeFromMesh(mesh, placement, closed)});
        return made.back().shape;
    }

    const Pose pose = PoseOf(placement);
    const Vec3 stretch{Length(placement.axes[0]), Length(placement.axes[1]),
                       Length(placement.axes[2])};
    const JPH::Vec3 half = ToJolt({std::abs(collider.size.x) * stretch.x * 0.5f,
                                   std::abs(collider.size.y) * stretch.y * 0.5f,
                                   std::abs(collider.size.z) * stretch.z * 0.5f});
    ShapeRef shape;
    if (collider.shape == Collider::Shape::Box) {
        shape = MakeBox(half);
    } else if (collider.shape == Collider::Shape::Sphere) {
        const float widest = std::max({stretch.x, stretch.y, stretch.z});
        shape = new JPH::SphereShape(
            std::max(std::abs(collider.size.x) * widest * 0.5f, kThinnest));
    } else {
        const float radius = std::max(
            std::abs(collider.size.x) * std::max(stretch.x, stretch.z) * 0.5f, kThinnest);
        const float straight = half.GetY() - radius; // half of the part between the round ends
        if (straight > kThinnest) {
            shape = new JPH::CapsuleShape(straight, radius);
        } else {
            shape = new JPH::SphereShape(radius);
        }
    }
    return Place(ToJolt(placement.Point(collider.center)), pose.rotation, shape);
}

ShapeRef ShapeMaker::MakeFromMesh(AssetId mesh, const Matrix4& placement, bool closed) const {
    std::vector<Vec3> corners = readMesh_(mesh);
    if (corners.size() < 3) {
        return nullptr;
    }
    for (Vec3& corner : corners) {
        corner = placement.Point(corner);
    }
    if (closed) {
        return WrapInPaper(corners);
    }
    // In a mirror, clockwise becomes counter-clockwise.
    const auto& [x, y, z] = placement.axes;
    const std::size_t second = Dot(x, Cross(y, z)) < 0.0f ? 2 : 1;
    JPH::TriangleList triangles;
    for (std::size_t i = 0; i + 2 < corners.size(); i += 3) {
        triangles.push_back(JPH::Triangle(ToJolt(corners[i]), ToJolt(corners[i + second]),
                                          ToJolt(corners[i + 3 - second])));
    }
    JPH::MeshShapeSettings settings(triangles);
    settings.SetEmbedded();
    const auto result = settings.Create();
    if (!result.IsValid()) {
        LogWarning(AssetName(mesh) + " cannot be solid: " + result.GetError().c_str());
        return nullptr;
    }
    return result.Get();
}

ShapeRef StandingCapsule(float height, float radius) {
    radius = std::max(radius, kThinnest);
    const float straight = std::max(height * 0.5f - radius, kThinnest);
    return Place(JPH::Vec3(0.0f, straight + radius, 0.0f), JPH::Quat::sIdentity(),
                 new JPH::CapsuleShape(straight, radius));
}

} // namespace engine
