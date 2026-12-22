#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "engine/api.h"
#include "engine/components.h"
#include "engine/environment.h"
#include "engine/matrix.h"

namespace engine {

// An entity is only an ID number. Its data is in the components attached to it.
using Entity = entt::entity;
inline constexpr Entity kNoEntity = entt::null;

class PrefabSource;

// Holds all entities of a scene, their components and their parents.
//
// ENGINE_API is on each function and not on the whole class, because exporting
// the class would make Windows export the EnTT code inside it too.
class World {
public:
    ENGINE_API World();
    ENGINE_API ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    Environment environment;

    // Where copies of prefabs come from. See prefab.h.
    PrefabSource* prefabs = nullptr;

    // New entities always get a Name and a Transform.
    ENGINE_API Entity CreateEntity(std::string name, Entity parent = kNoEntity);

    // Also destroys everything below the entity. Does nothing if it is already
    // gone. Do not call this while looping over a View; collect the entities first.
    ENGINE_API void DestroyEntity(Entity entity);

    // Copies an entity with all its components and everything below it. The copy
    // comes directly after the original.
    ENGINE_API Entity DuplicateEntity(Entity entity);

    // The same for an entity of another world. The copy comes last.
    ENGINE_API Entity CopyFrom(const World& other, Entity entity, Entity parent = kNoEntity);

    // Destroys all entities and resets the environment.
    ENGINE_API void Clear();

    // Returns the first entity with this name, or kNoEntity.
    ENGINE_API Entity Find(std::string_view name) const;

    bool IsValid(Entity entity) const { return registry_.valid(entity); }

    // --- Parents and children. A child moves, turns and scales with its parent.

    // Moves the entity below a new parent, or to the top level for kNoEntity. It
    // comes last, or directly before the given child of that parent.
    // Its Transform keeps its numbers, which now count from the new parent.
    // Returns false if the parent is the entity itself or something below it.
    ENGINE_API bool SetParent(Entity entity, Entity parent, Entity before = kNoEntity);

    // The same, but the entity stays where it is in the world: its Transform gets
    // new numbers. Use this to pick something up, for example.
    ENGINE_API bool SetParentInPlace(Entity entity, Entity parent, Entity before = kNoEntity);

    ENGINE_API Entity Parent(Entity entity) const;
    ENGINE_API const std::vector<Entity>& Children(Entity entity) const;

    // The entities without a parent, in the order they were added.
    const std::vector<Entity>& Roots() const { return roots_; }

    // Where the entity is in the world, with all its parents included.
    ENGINE_API Matrix4 WorldMatrix(Entity entity) const;

    // --- Components.

    template <Component T>
    T& Get(Entity entity) {
        return registry_.get<T>(entity);
    }
    template <Component T>
    const T& Get(Entity entity) const {
        return registry_.get<T>(entity);
    }

    // Adds a component, or replaces it if the entity already has one.
    template <Component T>
    T& Add(Entity entity, T component = {}) {
        return registry_.emplace_or_replace<T>(entity, std::move(component));
    }

    // Returns nullptr when the entity does not have this component.
    template <Component T>
    T* TryGet(Entity entity) {
        return registry_.try_get<T>(entity);
    }

    template <Component T>
    void Remove(Entity entity) {
        registry_.remove<T>(entity);
    }

    // All entities that have every listed component:
    //   for (auto [entity, name, transform] : world.View<Name, Transform>().each())
    template <Component... T>
    auto View() {
        return registry_.view<T...>();
    }

private:
    struct Family {
        Entity parent = kNoEntity;
        std::vector<Entity> children;
    };

    std::vector<Entity>& SiblingsBelow(Entity parent);

    entt::registry registry_;
    std::vector<Entity> roots_;
};

} // namespace engine
