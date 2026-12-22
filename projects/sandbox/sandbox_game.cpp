#include <cmath>

#include "engine/game.h"

// A tiny game that proves separately built code can change the editor's world.
//
// Try it: change kSpinSpeed, build again, then click "Load new build" and Play in
// the editor.
class SandboxGame : public engine::Game {
public:
    void OnStart(engine::World& world) override {
        cube_ = world.Find("Cube");
        satellite_ = world.Find("Satellite");
        engine::Log("The sandbox game has started."); // look in the Console
    }

    void OnUpdate(engine::World& world, float dt) override {
        time_ += dt;

        if (world.IsValid(cube_)) {
            auto& transform = world.Get<engine::Transform>(cube_);
            transform.rotation.y = std::fmod(transform.rotation.y + kSpinSpeed * dt, 360.0f);
        }

        if (world.IsValid(satellite_)) {
            auto& transform = world.Get<engine::Transform>(satellite_);
            transform.position.x = std::cos(time_) * kOrbitRadius;
            transform.position.z = std::sin(time_) * kOrbitRadius;
        }
    }

private:
    static constexpr float kSpinSpeed = 45.0f; // degrees per second
    static constexpr float kOrbitRadius = 2.2f;

    engine::Entity cube_ = engine::kNoEntity;
    engine::Entity satellite_ = engine::kNoEntity;
    float time_ = 0.0f;
};

ENGINE_GAME(SandboxGame)
