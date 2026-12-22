#include "engine/script.h"

using namespace engine;

// Turns its object around. The Interact key stops it, and starts it again.
class Spin : public Script {
public:
    float speed = 45.0f; // degrees per second

    void OnInteract(Entity player) override {
        spinning = !spinning;
    }

    void OnUpdate(float dt) override {
        if (spinning) {
            transform().rotation.y += speed * dt;
        }
    }

private:
    bool spinning = true;
};

REGISTER_SCRIPT(Spin, speed);
