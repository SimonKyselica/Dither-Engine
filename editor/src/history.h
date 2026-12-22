#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "engine/world.h"

#include "place_in_tree.h"

// A change to a small text file of the project, such as a material.
struct FileChange {
    std::filesystem::path file;
    engine::AssetId asset = engine::AssetId::None; // what must be read again
    std::optional<std::string> before;             // nothing = there was no file
    std::string after;
};

// Remembers the steps of a scene, for undo and redo.
//
// Each step is the whole scene as text. That takes more memory than storing only
// the changes, but it cannot forget anything: whatever a scene file can save,
// undo can bring back. New components need no undo code at all.
//
// A step can also contain a change to a file. History only remembers it. The
// editor writes the file before it calls Undo or Redo.
class History {
public:
    // Forgets all steps and begins with the world as it is now.
    void Start(engine::World& world);

    // Adds a step if the world is different from the last one.
    bool Commit(engine::World& world, engine::Entity selected);

    // Adds a step for a world and a file that changed together.
    void CommitWithFile(engine::World& world, engine::Entity selected, FileChange change);

    // Adds a step for a file alone.
    void CommitFile(FileChange change);

    // Call when files changed the world. That is not a step of its own.
    void Refresh(engine::World& world);

    // Lets undo and redo also bring back what was selected.
    void RememberSelection(const engine::World& world, engine::Entity selected);

    bool CanUndo() const { return current_ > 0; }
    bool CanRedo() const { return current_ + 1 < steps_.size(); }

    // The file that belongs to the step, or nullptr.
    const FileChange* FileToUndo() const;
    const FileChange* FileToRedo() const;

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
        std::optional<FileChange> file; // changed on the way to this step
    };

    void Add(Step step);
    engine::Entity GoTo(std::size_t step, engine::World& world);

    std::vector<Step> steps_;
    std::size_t current_ = 0;
    std::string savedScene_;
    bool saved_ = true;
};
