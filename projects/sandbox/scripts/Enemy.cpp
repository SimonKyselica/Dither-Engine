#include <cmath>

#include "engine/script.h"

using namespace engine;

// Walks from one place to the next, again and again. You hear its feet, so you know
// where it is without looking. When it is shot often enough, it falls down for a while.
//
// The object needs a CharacterController and a model with the animations Idle, Walk
// and Fall. The places are the objects below another one, which `path` names.
class Enemy : public Script {
public:
    std::string path = "Enemy path";
    float walkSpeed = 0.95f;  // as fast as the feet move in the animation
    float turnSpeed = 150.0f; // degrees per second
    float secondsToWait = 1.5f;
    float health = 3.0f;
    float secondsDown = 4.0f;

    void OnStart() override {
        healthLeft = health;
        for (const Entity place : world().Children(world().Find(path))) {
            places.push_back(world().WorldMatrix(place).origin);
        }
        if (places.empty()) {
            LogWarning("Enemy: there are no objects below " + path + ", so it stays here.");
        }
    }

    void OnDamage(float amount, Entity attacker) override {
        healthLeft -= amount;
        if (healthLeft <= 0.0f && down <= 0.0f) {
            down = secondsDown;
        }
    }

    void OnUpdate(float dt) override {
        CharacterController* body = TryGet<CharacterController>();
        Animator* animator = TryGet<Animator>();
        if (!body || !animator) {
            return;
        }
        const Vec3 moved = body->velocity; // what the walls left of the last step
        body->velocity.x = body->velocity.z = 0.0f;

        if (down > 0.0f) {
            down -= dt;
            animator->blendTime = 0.1f;
            animator->Play("Fall", false);
            if (down <= 0.0f) {
                healthLeft = health;
                wait = secondsToWait;
                animator->blendTime = 1.2f; // stands up slowly
                animator->Play("Idle");
            }
            return;
        }
        if (wait > 0.0f || places.empty()) {
            wait -= dt;
            animator->Play("Idle");
            return;
        }
        animator->blendTime = 0.3f;
        Walk(*body, *animator, moved, dt);
    }

private:
    void Walk(CharacterController& body, Animator& animator, Vec3 moved, float dt) {
        Vec3 way = places[next] - transform().position;
        way.y = 0.0f;
        // Something can be in the way, such as you. Then try the next place.
        stuck = walking && Length(moved) < walkSpeed * 0.2f ? stuck + dt : 0.0f;
        if (Length(way) < 0.2f || stuck > 1.0f) {
            next = (next + 1) % places.size();
            wait = secondsToWait;
            stuck = 0.0f;
            walking = false;
            return;
        }
        way = Normalize(way);
        transform().RotateTowardsY(std::atan2(-way.x, -way.z) / kDegreesToRadians, turnSpeed * dt);
        const Vec3 forward = ToMatrix({.rotation = transform().rotation}).Forward();
        // It only turns on the spot until it looks roughly the right way.
        walking = Dot(forward, way) > 0.7f;
        if (walking) {
            body.velocity.x = forward.x * walkSpeed;
            body.velocity.z = forward.z * walkSpeed;
        }

        animator.Play("Walk");
        // The feet touch the floor after one and after three quarters of the animation.
        if (animator.Passed(animator.length * 0.25f)) {
            PlaySound("sounds/step.wav", {.range = 14.0f});
        }
        if (animator.Passed(animator.length * 0.75f)) {
            PlaySound("sounds/step.wav", {.pitch = 0.88f, .range = 14.0f});
        }
    }

    std::vector<Vec3> places;
    std::size_t next = 0;
    bool walking = false;
    float wait = 0.0f;  // seconds until it walks on
    float stuck = 0.0f; // for how long it did not get any further
    float healthLeft = 0.0f;
    float down = 0.0f;  // seconds until it stands up
};

REGISTER_SCRIPT(Enemy, path, walkSpeed, turnSpeed, secondsToWait, health, secondsDown);
