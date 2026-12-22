#include "engine/prefab.h"

#include <algorithm>
#include <set>
#include <vector>

namespace engine {
namespace {

World* Find(World& world, AssetId prefab) {
    World* found = world.prefabs ? world.prefabs->FindPrefab(prefab) : nullptr;
    return found && !found->Roots().empty() ? found : nullptr;
}

void AssignKeysBelow(World& prefab, Entity entity) {
    const std::vector<Entity>& children = prefab.Children(entity);
    std::set<std::string> used;
    std::vector<Entity> withoutKey;
    for (const Entity child : children) {
        // An entity from a prefab inside this prefab already has a good key.
        const std::string& key = prefab.Get<PrefabLink>(child).key;
        if (key.empty() || !used.insert(key).second) {
            withoutKey.push_back(child);
        }
    }
    for (const Entity child : withoutKey) {
        const std::string& name = prefab.Get<Name>(child).value;
        const std::string base = name.empty() ? "Unnamed" : name;
        std::string key = base;
        for (int number = 2; !used.insert(key).second; ++number) {
            key = base + " (" + std::to_string(number) + ")";
        }
        prefab.Get<PrefabLink>(child).key = key;
    }
    for (const Entity child : children) {
        AssignKeysBelow(prefab, child);
    }
}

} // namespace

void AssignPrefabKeys(World& prefab) {
    for (const Entity entity : prefab.Roots()) {
        AssignKeysBelow(prefab, entity);
    }
}

Entity AddPrefab(World& world, AssetId prefab, Entity parent) {
    World* original = Find(world, prefab);
    if (!original) {
        return kNoEntity;
    }
    const Entity copy = world.CopyFrom(*original, original->Roots()[0], parent);
    world.Get<PrefabLink>(copy) = {.source = prefab, .key = {}, .unused = {}};
    return copy;
}

std::optional<Original> FindOriginal(World& world, Entity entity) {
    if (!world.IsValid(entity)) {
        return std::nullopt;
    }
    std::vector<Entity> path{entity}; // from the entity up to the top level
    while (world.Parent(path.back()) != kNoEntity) {
        path.push_back(world.Parent(path.back()));
    }
    std::optional<Original> original;
    for (auto step = path.rbegin(); step != path.rend(); ++step) {
        const PrefabLink& link = world.Get<PrefabLink>(*step);
        if (original) {
            const Entity next =
                ChildWithKey(*original->prefab, original->entity, link.key);
            // Something the user added has no key. A duplicate has one, but only
            // the first with the key counts.
            if (next != kNoEntity && ChildWithKey(world, world.Parent(*step), link.key) == *step) {
                original->entity = next;
                continue;
            }
            original.reset();
        }
        if (link.source != AssetId::None) {
            if (World* prefab = Find(world, link.source)) {
                original = Original{prefab, prefab->Roots()[0], *step};
            }
        }
    }
    return original;
}

Entity ChildWithKey(World& world, Entity parent, const std::string& key) {
    if (key.empty() || parent == kNoEntity) {
        return kNoEntity;
    }
    for (const Entity child : world.Children(parent)) {
        if (world.Get<PrefabLink>(child).key == key) {
            return child;
        }
    }
    return kNoEntity;
}

Entity ResetToPrefab(World& world, Entity copy) {
    const PrefabLink link = world.Get<PrefabLink>(copy);
    const Entity fresh = AddPrefab(world, link.source, world.Parent(copy));
    if (fresh == kNoEntity) {
        return copy;
    }
    world.SetParent(fresh, world.Parent(copy), copy); // the same place in the list
    world.Get<Name>(fresh) = Name(world.Get<Name>(copy));
    world.Get<Transform>(fresh) = Transform(world.Get<Transform>(copy));
    world.Get<PrefabLink>(fresh).key = link.key;
    world.DestroyEntity(copy);
    return fresh;
}

void Unpack(World& world, Entity copy) {
    PrefabLink& link = world.Get<PrefabLink>(copy);
    World* prefab = Find(world, link.source);
    // A prefab can itself begin with a copy of a model. That link stays.
    link.source =
        prefab ? prefab->Get<PrefabLink>(prefab->Roots()[0]).source : AssetId::None;
    link.unused.clear();
}

} // namespace engine
