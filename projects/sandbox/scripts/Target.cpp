#include "engine/script.h"

using namespace engine;

// Falls over when it is shot, and stands up again after a while. It turns around its
// own origin, so the model needs its origin at the bottom.
class Target : public Script {
public:
    float health = 1.0f;
    float secondsDown = 3.0f;

    void OnStart() override {
        standing = transform().rotation.x;
        healthLeft = health;
    }

    void OnDamage(float amount, Entity attacker) override {
        healthLeft -= amount;
        if (healthLeft <= 0.0f && wait <= 0.0f) {
            wait = secondsDown;
        }
    }

    void OnUpdate(float dt) override {
        const bool lies = wait > 0.0f;
        wait -= dt;
        if (lies && wait <= 0.0f) {
            healthLeft = health;
        }
        float& angle = transform().rotation.x;
        angle = lies ? MoveTowards(angle, standing - 85.0f, 400.0f * dt)
                     : MoveTowards(angle, standing, 120.0f * dt);
    }

private:
    float standing = 0.0f; // the angle at the start
    float healthLeft = 0.0f;
    float wait = 0.0f;     // seconds until it stands up
};

REGISTER_SCRIPT(Target, health, secondsDown);
