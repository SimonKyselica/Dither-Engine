#include "engine/script.h"

using namespace engine;

// Turns its object around. Change a value in the Inspector and press Play.
class Spin : public Script {
public:
    float speed = 60.0f; // degrees per second

    void OnUpdate(float dt) override {
        transform().rotation.y += speed * dt;
    }
};

REGISTER_SCRIPT(Spin, speed);
