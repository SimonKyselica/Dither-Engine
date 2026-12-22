#include <algorithm>

#include "engine/script.h"

using namespace engine;

// Walks and looks around. The keys are in the editor's Input panel.
//
// There are no collisions yet, so the player can walk through walls. Milestone 6
// adds a real character controller.
class Player : public Script {
public:
    float walkSpeed = 2.5f; // units per second
    float runSpeed = 5.0f;
    float reach = 3.0f; // how far away things can be used

    void OnStart() override {
        input().LockMouse(true);
    }

    void OnUpdate(float dt) override {
        Vec3& angles = transform().rotation;
        angles.y -= input().Value("Look right") * dt;
        angles.x = std::clamp(angles.x + input().Value("Look up") * dt, -85.0f, 85.0f);

        // Only the turn counts for walking. Looking up must not lift the player.
        const Matrix4 body = ToMatrix({.rotation = {0.0f, angles.y, 0.0f}});
        Vec3 step = body.Direction(
            {input().Value("Move right"), 0.0f, -input().Value("Move forward")});
        if (Length(step) > 1.0f) {
            step = Normalize(step); // walking diagonally is not faster
        }
        transform().position += step * ((input().Held("Run") ? runSpeed : walkSpeed) * dt);

        if (input().Pressed("Interact")) {
            Interact(FindTarget(body.Direction({0.0f, 0.0f, -1.0f})));
        }
    }

private:
    // The object with a script that is closest to the middle of the view.
    Entity FindTarget(Vec3 forward) {
        Entity best = kNoEntity;
        float bestMatch = 0.7f; // 1 = exactly in the middle, 0 = at the side
        for (auto [other, scripts] : world().View<Scripts>().each()) {
            Vec3 way = world().WorldMatrix(other).origin - transform().position;
            way.y = 0.0f;
            const float match = Dot(Normalize(way), forward);
            if (other != entity() && Length(way) < reach && match > bestMatch) {
                best = other;
                bestMatch = match;
            }
        }
        return best;
    }
};

REGISTER_SCRIPT(Player, walkSpeed, runSpeed, reach);
