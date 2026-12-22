#include <cmath>

#include "engine/script.h"

using namespace engine;

// Moves its entity by `step` per update.
class Mover : public Script {
public:
    float step = TEST_STEP;

    void OnUpdate(float) override { transform().position.x += step; }
};
REGISTER_SCRIPT(Mover, step);

// Turns around, and says hello.
class Spin : public Script {
public:
    float speed = 45.0f; // degrees per second
    std::string greeting = "The game has started.";

    void OnStart() override { Log(greeting); }
    void OnUpdate(float dt) override {
        transform().rotation.y = std::fmod(transform().rotation.y + speed * dt, 360.0f);
    }
};
REGISTER_SCRIPT(Spin, speed, greeting);
