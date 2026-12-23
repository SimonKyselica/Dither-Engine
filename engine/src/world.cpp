#include "engine/world.h"

#include <algorithm>
#include <tuple>
#include <type_traits>
#include <utility>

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
    registry_.emplace<PrefabLink>(entity);
    registry_.emplace<Family>(entity).parent = parent;
    SiblingsBelow(parent).push_back(entity);
    return entity;
}

void World::DestroyEntity(Entity entity) {
    if (!IsValid(entity)) {
        return; // two scripts may want to destroy the same thing
    }
    std::erase(SiblingsBelow(Parent(entity)), entity);

    // Collect everything below first, because destroying changes the lists.
    std::vector<Entity> doomed{entity};
    for (std::size_t i = 0; i < doomed.size(); ++i) {
        const std::vector<Entity>& children = Children(doomed[i]);
        doomed.insert(doomed.end(), children.begin(), children.end());
    }
    registry_.destroy(doomed.begin(), doomed.end());
}

Entity World::CopyFrom(const World& other, Entity entity, Entity parent) {
    const Entity copy = CreateEntity({}, parent);
    const auto copyComponent = [&]<typename T>(std::type_identity<T>) {
        if (const T* component = other.registry_.try_get<T>(entity)) {
            // Copy it first: adding a component can move the others in memory.
            T value = *component;
            registry_.emplace_or_replace<T>(copy, std::move(value));
        }
    };
    [&]<typename... T>(std::tuple<T...>*) {
        (copyComponent(std::type_identity<T>{}), ...);
    }(static_cast<AllComponents*>(nullptr));

    const std::vector<Entity> children = other.Children(entity); // a copy, for the same reason
    for (const Entity child : children) {
        CopyFrom(other, child, copy);
    }
    return copy;
}

Entity World::DuplicateEntity(Entity entity) {
    const Entity parent = Parent(entity);
    const Entity copy = CopyFrom(*this, entity, parent);
    std::vector<Entity>& siblings = SiblingsBelow(parent);
    siblings.pop_back(); // the copy was added at the end
    siblings.insert(std::find(siblings.begin(), siblings.end(), entity) + 1, copy);
    // Within a prefab, only the first one follows the original.
    registry_.get<PrefabLink>(copy).key.clear();
    return copy;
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

bool World::SetParent(Entity entity, Entity parent, Entity before) {
    for (Entity above = parent; above != kNoEntity; above = Parent(above)) {
        if (above == entity) {
            return false;
        }
    }
    if (before == entity) {
        return true; // already there
    }
    std::erase(SiblingsBelow(Parent(entity)), entity);
    registry_.get<Family>(entity).parent = parent;
    std::vector<Entity>& siblings = SiblingsBelow(parent);
    // When `before` is not one of them, this is the end of the list.
    siblings.insert(std::find(siblings.begin(), siblings.end(), before), entity);
    return true;
}

bool World::SetParentInPlace(Entity entity, Entity parent, Entity before) {
    const Matrix4 placement = WorldMatrix(entity);
    const Entity oldParent = Parent(entity);
    if (!SetParent(entity, parent, before)) {
        return false;
    }
    if (parent == oldParent) {
        return true; // only the order changed, so keep the exact numbers
    }
    const auto toParent = Inverse(parent == kNoEntity ? Matrix4{} : WorldMatrix(parent));
    if (toParent) {
        Transform& transform = registry_.get<Transform>(entity);
        transform = ToTransform(*toParent * placement, transform.rotation);
    }
    return true;
}

Entity World::Parent(Entity entity) const {
    return registry_.get<Family>(entity).parent;
}

const std::vector<Entity>& World::Children(Entity entity) const {
    // Scripts often ask for the children of something that Find did not find.
    static const std::vector<Entity> kNone;
    return IsValid(entity) ? registry_.get<Family>(entity).children : kNone;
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
