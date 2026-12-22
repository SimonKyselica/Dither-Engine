#include "place_in_tree.h"

#include <algorithm>

using engine::Entity;
using engine::kNoEntity;

const std::vector<Entity>& ChildrenOf(const engine::World& world, Entity parent) {
    return parent == kNoEntity ? world.Roots() : world.Children(parent);
}

PlaceInTree FindPlace(const engine::World& world, Entity entity) {
    PlaceInTree place;
    while (world.IsValid(entity)) {
        const Entity parent = world.Parent(entity);
        const auto& siblings = ChildrenOf(world, parent);
        const auto position = std::find(siblings.begin(), siblings.end(), entity);
        place.insert(place.begin(), static_cast<std::size_t>(position - siblings.begin()));
        entity = parent;
    }
    return place;
}

Entity EntityAt(const engine::World& world, const PlaceInTree& place) {
    Entity entity = kNoEntity;
    for (const std::size_t index : place) {
        const auto& siblings = ChildrenOf(world, entity);
        if (index >= siblings.size()) {
            return kNoEntity;
        }
        entity = siblings[index];
    }
    return entity;
}
