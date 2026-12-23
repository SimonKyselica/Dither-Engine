#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "engine/script.h"

using namespace engine;

// Walks, jumps, crouches and looks around. The keys are in the editor's Input panel.
//
// The object needs a CharacterController, which stops it at walls and climbs stairs,
// and an object with a Camera below it: the eyes.
class Player : public Script {
public:
    float walkSpeed = 2.5f; // units per second
    float runSpeed = 5.0f;
    float crouchSpeed = 1.2f;
    float jumpSpeed = 4.2f; // jumps almost 1 unit high
    float reach = 2.0f;     // how far away things can be used

    void OnStart() override {
        if (!TryGet<CharacterController>()) {
            throw std::runtime_error("the Player needs a Character controller");
        }
        for (const Entity child : world().Children(entity())) {
            if (world().TryGet<Camera>(child)) {
                eyes = child;
            }
        }
        if (eyes == kNoEntity) {
            throw std::runtime_error("the Player needs an object with a Camera below it");
        }
        standingHeight = eyeHeight = world().Get<Transform>(eyes).position.y;
        feet = transform().position.y;
        input().LockMouse(true);
    }

    void OnUpdate(float dt) override {
        Look(dt);
        Walk();
        MoveEyes(dt);
        if (input().Pressed("Interact")) {
            const Matrix4 view = world().WorldMatrix(eyes);
            Interact(physics().Raycast(view.origin, view.Forward(), reach, entity()).entity);
        }
    }

private:
    // The whole body turns around, but only the eyes look up and down.
    void Look(float dt) {
        transform().rotation.y -= input().Value("Look right") * dt;
        float& up = world().Get<Transform>(eyes).rotation.x;
        up = std::clamp(up + input().Value("Look up") * dt, -85.0f, 85.0f);
    }

    void Walk() {
        CharacterController& body = *TryGet<CharacterController>();
        Vec3 step = ToMatrix({.rotation = transform().rotation})
                        .Direction({input().Value("Move right"), 0.0f,
                                    -input().Value("Move forward")});
        if (Length(step) > 1.0f) {
            step = Normalize(step); // walking diagonally is not faster
        }
        const float speed = body.crouching           ? crouchSpeed
                            : input().Held("Run") ? runSpeed
                                                  : walkSpeed;
        body.velocity.x = step.x * speed;
        body.velocity.z = step.z * speed;
        if (body.onGround && input().Pressed("Jump")) {
            body.velocity.y = jumpSpeed;
        }
        body.wantsToCrouch = input().Held("Crouch");
    }

    void MoveEyes(float dt) {
        const CharacterController& body = *TryGet<CharacterController>();
        const float height =
            standingHeight - (body.crouching ? body.height - body.crouchHeight : 0.0f);
        // Every step of the stairs lifts the feet at once. The eyes follow smoothly.
        if (body.onGround) {
            eyeHeight -= transform().position.y - feet;
        }
        feet = transform().position.y;
        eyeHeight += (height - eyeHeight) * (1.0f - std::exp(-12.0f * dt));
        world().Get<Transform>(eyes).position.y = eyeHeight;
    }

    Entity eyes = kNoEntity;
    float standingHeight = 0.0f; // of the eyes above the floor
    float eyeHeight = 0.0f;      // the same right now
    float feet = 0.0f;           // where they were in the last frame
};

REGISTER_SCRIPT(Player, walkSpeed, runSpeed, crouchSpeed, jumpSpeed, reach);
