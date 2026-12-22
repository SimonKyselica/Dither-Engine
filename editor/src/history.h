#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "engine/world.h"

#include "place_in_tree.h"

// Remembers the steps of a scene, for undo and redo.
//
// Each step is the whole scene as text. That takes more memory than storing only
// the changes, but it cannot forget anything: whatever a scene file can save,
// undo can bring back. New components need no undo code at all.
class History {
public:
    // Forgets all steps and begins with the world as it is now.
    void Start(engine::World& world);

    // Adds a step if the world is different from the last one.
    bool Commit(engine::World& world, engine::Entity selected);

    // Lets undo and redo also bring back what was selected.
    void RememberSelection(const engine::World& world, engine::Entity selected);

    bool CanUndo() const { return current_ > 0; }
    bool CanRedo() const { return current_ + 1 < steps_.size(); }

    // Change the world to the step before or after. They return what was
    // selected then. All entities get new IDs.
    engine::Entity Undo(engine::World& world);
    engine::Entity Redo(engine::World& world);

    // Whether the current step is the same as the scene file.
    void MarkSaved();
    bool IsSaved() const { return saved_; }

private:
    struct Step {
        std::string scene;
        PlaceInTree selected;
    };

    engine::Entity GoTo(std::size_t step, engine::World& world);

    std::vector<Step> steps_;
    std::size_t current_ = 0;
    std::string savedScene_;
    bool saved_ = true;
};
