#include "engine/script.h"

using namespace engine;

// Shoots at whatever is in the middle of the view. It belongs on the object with the
// Camera. If that also has a Light, every shot makes it flash. Give it an intensity
// of 0, so that it is dark until then.
class Gun : public Script {
public:
    float damage = 1.0f;
    float range = 50.0f;
    float push = 40.0f; // how hard a shot hits loose things
    float secondsBetweenShots = 0.2f;
    float flash = 3.0f; // how bright

    void OnUpdate(float dt) override {
        wait -= dt;
        if (Light* light = TryGet<Light>()) {
            light->intensity = MoveTowards(light->intensity, 0.0f, flash * 12.0f * dt);
        }
        if (wait <= 0.0f && input().Pressed("Fire")) {
            wait = secondsBetweenShots;
            Shoot();
        }
    }

private:
    void Shoot() {
        if (Light* light = TryGet<Light>()) {
            light->intensity = flash;
        }
        PlaySound("sounds/shot.wav", {.volume = 0.7f});
        // The shot starts inside the player, so that one must be ignored.
        const Entity player = world().Parent(entity());
        const Matrix4 view = world().WorldMatrix(entity());
        if (const RayHit hit = physics().Raycast(view.origin, view.Forward(), range, player)) {
            Damage(hit.entity, damage);
            physics().Push(hit.entity, view.Forward() * push, hit.position);
        }
    }

    float wait = 0.0f;
};

REGISTER_SCRIPT(Gun, damage, range, push, secondsBetweenShots, flash);
