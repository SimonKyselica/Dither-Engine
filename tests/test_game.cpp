#include "engine/game.h"

// Moves "Target" by TEST_STEP per update.
class TestGame : public engine::Game {
public:
    void OnStart(engine::World& world) override {
        target_ = world.Find("Target");
    }
    void OnUpdate(engine::World& world, float) override {
        if (world.IsValid(target_)) {
            world.Get<engine::Transform>(target_).position.x += TEST_STEP;
        }
    }

private:
    engine::Entity target_ = engine::kNoEntity;
};

ENGINE_GAME(TestGame)
