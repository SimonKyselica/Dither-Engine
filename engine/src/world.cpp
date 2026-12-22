#include "engine/world.h"

#include <algorithm>

namespace engine {
namespace {

// EnTT creates the storage for a component the first time it is used. If a game
// library did that, the storage would depend on code that disappears when the
// library is unloaded, and the editor would crash later. Creating all storage
// here keeps it owned by the engine.
template <typename... T>
void CreateStorage(entt::registry& registry, std::tuple<T...>*) {
    (registry.storage<T>(), ...);
}

} // namespace

World::World() {
    CreateStorage(registry_, static_cast<AllComponents*>(nullptr));
    registry_.storage<Family>();
}

World::~World() = default;

Entity World::CreateEntity(std::string name, Entity parent) {
    const Entity entity = registry_.create();
    registry_.emplace<Name>(entity, std::move(name));
    registry_.emplace<Transform>(entity);
    registry_.emplace<Family>(entity).parent = parent;
    SiblingsBelow(parent).push_back(entity);
    return entity;
}

void World::DestroyEntity(Entity entity) {
    std::erase(SiblingsBelow(Parent(entity)), entity);

    // Collect everything below first, because destroying changes the lists.
    std::vector<Entity> doomed{entity};
    for (std::size_t i = 0; i < doomed.size(); ++i) {
        const std::vector<Entity>& children = Children(doomed[i]);
        doomed.insert(doomed.end(), children.begin(), children.end());
    }
    registry_.destroy(doomed.begin(), doomed.end());
}

void World::Clear() {
    registry_.clear();
    roots_.clear();
    environment = {};
}

Entity World::Find(std::string_view name) const {
    // Searches in the order of the tree, so the result does not depend on how
    // EnTT happens to store things.
    std::vector<Entity> open(roots_.rbegin(), roots_.rend());
    while (!open.empty()) {
        const Entity entity = open.back();
        open.pop_back();
        if (registry_.get<Name>(entity).value == name) {
            return entity;
        }
        const std::vector<Entity>& children = Children(entity);
        open.insert(open.end(), children.rbegin(), children.rend());
    }
    return kNoEntity;
}

bool World::SetParent(Entity entity, Entity parent) {
    for (Entity above = parent; above != kNoEntity; above = Parent(above)) {
        if (above == entity) {
            return false;
        }
    }
    std::erase(SiblingsBelow(Parent(entity)), entity);
    registry_.get<Family>(entity).parent = parent;
    SiblingsBelow(parent).push_back(entity);
    return true;
}

Entity World::Parent(Entity entity) const {
    return registry_.get<Family>(entity).parent;
}

const std::vector<Entity>& World::Children(Entity entity) const {
    return registry_.get<Family>(entity).children;
}

Matrix4 World::WorldMatrix(Entity entity) const {
    Matrix4 result = ToMatrix(registry_.get<Transform>(entity));
    for (Entity above = Parent(entity); above != kNoEntity; above = Parent(above)) {
        result = ToMatrix(registry_.get<Transform>(above)) * result;
    }
    return result;
}

std::vector<Entity>& World::SiblingsBelow(Entity parent) {
    return parent == kNoEntity ? roots_ : registry_.get<Family>(parent).children;
}

} // namespace engine
