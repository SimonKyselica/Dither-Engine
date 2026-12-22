#include "engine/camera_view.h"

#include <vector>

namespace engine {
namespace {

Entity FindCameraIn(World& world, const std::vector<Entity>& entities) {
    for (const Entity entity : entities) {
        if (world.TryGet<Camera>(entity)) {
            return entity;
        }
        if (const Entity below = FindCameraIn(world, world.Children(entity)); below != kNoEntity) {
            return below;
        }
    }
    return kNoEntity;
}

} // namespace

Entity FindCamera(World& world) {
    return FindCameraIn(world, world.Roots());
}

CameraView ViewFrom(World& world, Entity camera) {
    const Matrix4 placement = world.WorldMatrix(camera);
    const Vec3 rotation = RotationOf(placement);
    return {
        .position = placement.origin,
        .yaw = rotation.y,
        .pitch = rotation.x,
        .roll = rotation.z,
        .fieldOfView = world.Get<Camera>(camera).fieldOfView,
    };
}

} // namespace engine
