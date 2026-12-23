#include "engine/script.h"

using namespace engine;

// Opens and closes when the player presses the Interact key in front of it. It
// turns around its own origin, so the model needs its origin at the hinges.
class Door : public Script {
public:
    float openAngle = 90.0f; // degrees; a negative angle opens the other way
    float speed = 120.0f;    // degrees per second

    void OnStart() override {
        closedAngle = transform().rotation.y;
    }

    void OnInteract(Entity player) override {
        open = !open;
        PlaySound("sounds/creak.wav", {.pitch = open ? 1.0f : 1.15f});
    }

    void OnUpdate(float dt) override {
        const float target = open ? closedAngle + openAngle : closedAngle;
        transform().RotateTowardsY(target, speed * dt);
    }

private:
    bool open = false;
    float closedAngle = 0.0f;
};

REGISTER_SCRIPT(Door, openAngle, speed);
