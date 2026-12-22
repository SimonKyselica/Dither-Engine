#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "engine/api.h"
#include "engine/scene_file.h"
#include "engine/world.h"

namespace engine {

// A prefab is an object, with everything below it, that is saved in a file of its
// own. Scenes only store which file it is, and what is different in this one
// place. When the file changes, all copies follow, and keep their differences.
//
// A model from Blender works in exactly the same way, except that the engine
// cannot write its file.

// Where prefabs come from. AssetLibrary is the real one.
class PrefabSource {
public:
    virtual ~PrefabSource() = default;

    // Returns a world with one entity at the top level: the original that all
    // copies are made from. Returns nullptr if there is no such prefab.
    virtual World* FindPrefab(AssetId prefab) = 0;
};

// Adds a copy of a prefab or model to the world:
//   AddPrefab(world, Asset("prefabs/enemy.prefab"))
// Returns kNoEntity if it does not exist.
ENGINE_API Entity AddPrefab(World& world, AssetId prefab, Entity parent = kNoEntity);

// The entity inside the prefab that an entity of the world was copied from.
struct Original {
    World* prefab = nullptr;
    Entity entity = kNoEntity;
    Entity copy = kNoEntity; // the top entity of the copy in the world
};

// Returns nothing for entities that do not belong to a prefab.
ENGINE_API std::optional<Original> FindOriginal(World& world, Entity entity);

// Turns a copy back into the prefab as it is in its file. Only its name and place
// stay. The entity gets a new ID, which is returned.
ENGINE_API Entity ResetToPrefab(World& world, Entity copy);

// Makes a copy independent, so it no longer follows the file.
ENGINE_API void Unpack(World& world, Entity copy);

// The text of a prefab file with this entity in it. If it is a copy of a prefab,
// the text describes a new version of that prefab.
ENGINE_API std::string PrefabToText(World& world, Entity entity);

// Replaces everything in the world with the entity from a prefab file.
ENGINE_API SceneLoadResult PrefabFromText(std::string_view text, World& world);

// The first child with this key, or kNoEntity.
ENGINE_API Entity ChildWithKey(World& world, Entity parent, const std::string& key);

// Gives every entity of a prefab a key that differs from its neighbours'. Copies
// use the keys to find their originals. For makers of a PrefabSource.
ENGINE_API void AssignPrefabKeys(World& prefab);

} // namespace engine
