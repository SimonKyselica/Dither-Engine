#include "history.h"

#include <utility>

#include "engine/scene_file.h"

using engine::Entity;
using engine::World;

namespace {

constexpr std::size_t kMostSteps = 500;
constexpr std::size_t kMostMemory = 64 * 1024 * 1024;

} // namespace

void History::Start(World& world) {
    steps_.clear();
    steps_.push_back({engine::SceneToText(world), {}, {}});
    current_ = 0;
    MarkSaved();
}

bool History::Commit(World& world, Entity selected) {
    std::string scene = engine::SceneToText(world);
    if (scene == steps_[current_].scene) {
        return false;
    }
    Add({std::move(scene), FindPlace(world, selected), {}});
    return true;
}

void History::CommitWithFile(World& world, Entity selected, FileChange change) {
    Add({engine::SceneToText(world), FindPlace(world, selected), std::move(change)});
}

void History::CommitFile(FileChange change) {
    Step step = steps_[current_];
    step.file = std::move(change);
    Add(std::move(step));
}

void History::Add(Step step) {
    steps_.resize(current_ + 1); // a new change replaces everything to redo
    steps_.push_back(std::move(step));

    std::size_t memory = 0;
    for (const Step& s : steps_) {
        memory += s.scene.size();
    }
    while (steps_.size() > 2 && (steps_.size() > kMostSteps || memory > kMostMemory)) {
        memory -= steps_.front().scene.size();
        steps_.erase(steps_.begin());
    }
    current_ = steps_.size() - 1;
    saved_ = steps_[current_].scene == savedScene_;
}

void History::Refresh(World& world) {
    // The text can differ although nobody changed the scene. For example, a colour
    // is no longer stored once the prefab has the same one.
    std::string scene = engine::SceneToText(world);
    if (saved_) {
        savedScene_ = scene;
    }
    steps_[current_].scene = std::move(scene);
}

const FileChange* History::FileToUndo() const {
    return CanUndo() && steps_[current_].file ? &*steps_[current_].file : nullptr;
}

const FileChange* History::FileToRedo() const {
    return CanRedo() && steps_[current_ + 1].file ? &*steps_[current_ + 1].file : nullptr;
}

void History::RememberSelection(const World& world, Entity selected) {
    steps_[current_].selected = FindPlace(world, selected);
}

Entity History::GoTo(std::size_t step, World& world) {
    current_ = step;
    engine::SceneFromText(steps_[current_].scene, world);
    saved_ = steps_[current_].scene == savedScene_;
    Refresh(world);
    return EntityAt(world, steps_[current_].selected);
}

Entity History::Undo(World& world) {
    return GoTo(CanUndo() ? current_ - 1 : current_, world);
}

Entity History::Redo(World& world) {
    return GoTo(CanRedo() ? current_ + 1 : current_, world);
}

void History::MarkSaved() {
    savedScene_ = steps_[current_].scene;
    saved_ = true;
}
