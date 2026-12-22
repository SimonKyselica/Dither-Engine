#pragma once

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "engine/math.h"

namespace engine {

// Must match MAX_LIGHTS in shaders.h.
inline constexpr std::size_t kMaxLightsPerObject = 8;

struct ActiveLight {
    bool directional = false;
    Vec3 position; // for directional lights: the direction towards the light
    Vec3 color;    // already multiplied by the intensity
    float range = 0.0f;
};

// Picks the lights that can reach an object, up to the limit. Directional
// lights come first, then the nearest point lights. A level may therefore have
// any number of lights, as long as few of them reach the same object.
inline std::vector<ActiveLight> PickLights(const std::vector<ActiveLight>& lights, Vec3 center,
                                           float radius) {
    std::vector<std::pair<float, ActiveLight>> candidates;
    for (const ActiveLight& light : lights) {
        const float distance =
            light.directional ? -1.0f : std::max(0.0f, Length(light.position - center) - radius);
        if (light.directional || distance < light.range) {
            candidates.emplace_back(distance, light);
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<ActiveLight> result;
    for (std::size_t i = 0; i < std::min(candidates.size(), kMaxLightsPerObject); ++i) {
        result.push_back(candidates[i].second);
    }
    return result;
}

} // namespace engine
