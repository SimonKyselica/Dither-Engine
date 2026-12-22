#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "engine/world.h"

// Loading a scene gives all entities new IDs. To keep the selection, remember
// its place in the tree: "third at the top, then the first child".
//
// Parts of a model are found by their key instead, because a new version of the
// model may have them in another order.
struct StepInTree {
    std::string key;
    std::size_t number = 0; // among the neighbours without a key
};
using PlaceInTree = std::vector<StepInTree>;

PlaceInTree FindPlace(const engine::World& world, engine::Entity entity);

// Returns kNoEntity when nothing is at that place any more.
engine::Entity EntityAt(const engine::World& world, const PlaceInTree& place);

// The entities directly below a parent, or at the top level for kNoEntity.
const std::vector<engine::Entity>& ChildrenOf(const engine::World& world, engine::Entity parent);
