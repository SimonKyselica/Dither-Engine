#include <algorithm>
#include <random>

#include "engine/script.h"

using namespace engine;

// Makes a lamp flicker, as if it could go out at any moment.
class Flicker : public Script {
public:
    float darkest = 0.3f;       // how much light is left at the worst moment
    float changesPerSecond = 8.0f;

    void OnStart() override {
        if (const Light* light = TryGet<Light>()) {
            intensity = light->intensity;
        }
        if (const MeshRenderer* bulb = TryGet<MeshRenderer>()) {
            color = bulb->tint;
        }
    }

    void OnUpdate(float dt) override {
        wait -= dt;
        if (wait > 0.0f) {
            return;
        }
        wait = 1.0f / std::max(changesPerSecond, 0.1f);
        // Mostly bright, and dark only now and then.
        const float chance = std::uniform_real_distribution<float>(0.0f, 1.0f)(random);
        const float brightness = chance < 0.3f ? darkest + chance * (1.0f - darkest) : 1.0f;
        if (Light* light = TryGet<Light>()) {
            light->intensity = intensity * brightness;
        }
        if (MeshRenderer* bulb = TryGet<MeshRenderer>()) {
            bulb->tint = color * brightness;
        }
    }

private:
    std::minstd_rand random{std::random_device{}()};
    float wait = 0.0f;
    float intensity = 1.0f;
    Vec3 color{1.0f, 1.0f, 1.0f};
};

REGISTER_SCRIPT(Flicker, darkest, changesPerSecond);
