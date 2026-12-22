#pragma once

#include <string>
#include <string_view>
#include <utility>

#include <entt/entt.hpp>

#include "engine/api.h"
#include "engine/components.h"

namespace engine {

// An entity is only an ID number. Its data is in the components attached to it.
using Entity = entt::entity;
inline constexpr Entity kNoEntity = entt::null;

// Holds all entities and their components.
//
// ENGINE_API is on each function and not on the whole class, because exporting
// the class would make Windows export the EnTT code inside it too.
class World {
public:
    ENGINE_API World();
    ENGINE_API ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // New entities always get a Name and a Transform.
    ENGINE_API Entity CreateEntity(std::string name);
    ENGINE_API void DestroyEntity(Entity entity);

    // Returns the first entity with this name, or kNoEntity.
    ENGINE_API Entity Find(std::string_view name) const;

    bool IsValid(Entity entity) const { return registry_.valid(entity); }

    template <Component T>
    T& Get(Entity entity) {
        return registry_.get<T>(entity);
    }

    // Adds a component, or replaces it if the entity already has one.
    template <Component T>
    T& Add(Entity entity, T component) {
        return registry_.emplace_or_replace<T>(entity, std::move(component));
    }

    // Returns nullptr when the entity does not have this component.
    template <Component T>
    T* TryGet(Entity entity) {
        return registry_.try_get<T>(entity);
    }

    // All entities that have every listed component:
    //   for (auto [entity, name, transform] : world.View<Name, Transform>().each())
    template <Component... T>
    auto View() {
        return registry_.view<T...>();
    }

private:
    entt::registry registry_;
};

} // namespace engine
