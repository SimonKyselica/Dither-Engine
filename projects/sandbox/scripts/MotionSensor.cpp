#include "engine/script.h"

using namespace engine;

// Switches a lamp on while somebody is near. It belongs on an object with a Collider
// that is a trigger.
class MotionSensor : public Script {
public:
    std::string lamp = "Lamp"; // the name of the object

    void OnStart() override {
        target = world().Find(lamp);
        if (const Light* light = world().TryGet<Light>(target)) {
            brightness = light->intensity;
        } else {
            LogWarning("MotionSensor: there is no light called " + lamp + ".");
            target = kNoEntity;
        }
        if (const MeshRenderer* bulb = world().TryGet<MeshRenderer>(target)) {
            color = bulb->tint;
        }
        Switch(false);
    }

    void OnTriggerEnter(Entity other) override {
        ++visitors;
        Switch(true);
    }

    void OnTriggerExit(Entity other) override {
        --visitors;
        Switch(visitors > 0);
    }

private:
    void Switch(bool on) {
        if (Light* light = world().TryGet<Light>(target)) {
            light->intensity = on ? brightness : 0.0f;
        }
        if (MeshRenderer* bulb = world().TryGet<MeshRenderer>(target)) {
            bulb->tint = on ? color : color * 0.15f;
        }
    }

    Entity target = kNoEntity;
    int visitors = 0;
    float brightness = 0.0f;
    Vec3 color{1.0f, 1.0f, 1.0f};
};

REGISTER_SCRIPT(MotionSensor, lamp);
