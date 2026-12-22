#include "place_in_tree.h"

#include <algorithm>
#include <utility>

using engine::Entity;
using engine::kNoEntity;

const std::vector<Entity>& ChildrenOf(const engine::World& world, Entity parent) {
    return parent == kNoEntity ? world.Roots() : world.Children(parent);
}

static const std::string& KeyOf(const engine::World& world, Entity entity) {
    return world.Get<engine::PrefabLink>(entity).key;
}

PlaceInTree FindPlace(const engine::World& world, Entity entity) {
    PlaceInTree place;
    while (world.IsValid(entity)) {
        const Entity parent = world.Parent(entity);
        StepInTree step{.key = KeyOf(world, entity)};
        for (const Entity sibling : ChildrenOf(world, parent)) {
            if (sibling == entity) {
                break;
            }
            step.number += KeyOf(world, sibling).empty() ? 1 : 0;
        }
        place.insert(place.begin(), std::move(step));
        entity = parent;
    }
    return place;
}

Entity EntityAt(const engine::World& world, const PlaceInTree& place) {
    Entity entity = kNoEntity;
    for (const StepInTree& step : place) {
        const auto& siblings = ChildrenOf(world, entity);
        std::size_t number = 0;
        const auto found = std::find_if(siblings.begin(), siblings.end(), [&](Entity sibling) {
            const std::string& key = KeyOf(world, sibling);
            return step.key.empty() ? key.empty() && number++ == step.number : key == step.key;
        });
        if (found == siblings.end()) {
            return kNoEntity;
        }
        entity = *found;
    }
    return entity;
}
