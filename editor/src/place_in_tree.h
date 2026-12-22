#pragma once

#include <cstddef>
#include <vector>

#include "engine/world.h"

// Loading a scene gives all entities new IDs. To keep the selection, remember
// its place in the tree: "third at the top, then the first child".
using PlaceInTree = std::vector<std::size_t>;

PlaceInTree FindPlace(const engine::World& world, engine::Entity entity);

// Returns kNoEntity when nothing is at that place any more.
engine::Entity EntityAt(const engine::World& world, const PlaceInTree& place);

// The entities directly below a parent, or at the top level for kNoEntity.
const std::vector<engine::Entity>& ChildrenOf(const engine::World& world, engine::Entity parent);
