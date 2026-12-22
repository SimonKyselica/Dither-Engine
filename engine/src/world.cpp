#include "engine/world.h"

#include <utility>

namespace engine {

World::World() {
    // EnTT creates the storage for a component the first time it is used. If a
    // game library did that, the storage would depend on code that disappears
    // when the library is unloaded, and the editor would crash later. Creating
    // all storage here keeps it owned by the engine.
    registry_.storage<Name>();
    registry_.storage<Transform>();
    registry_.storage<MeshRenderer>();
    registry_.storage<Light>();
}

World::~World() = default;

Entity World::CreateEntity(std::string name) {
    const Entity entity = registry_.create();
    registry_.emplace<Name>(entity, std::move(name));
    registry_.emplace<Transform>(entity);
    return entity;
}

void World::DestroyEntity(Entity entity) {
    registry_.destroy(entity);
}

Entity World::Find(std::string_view name) const {
    for (auto [entity, component] : registry_.view<const Name>().each()) {
        if (component.value == name) {
            return entity;
        }
    }
    return kNoEntity;
}

} // namespace engine
