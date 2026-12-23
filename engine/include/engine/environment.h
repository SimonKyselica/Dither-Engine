#pragma once

#include "engine/asset_id.h"
#include "engine/math.h"

namespace engine {

// The surroundings of one scene. Unlike RenderSettings, which is the look of the
// whole game, every scene has its own and saves it.
struct Environment {
    Vec3 skyColor{0.05f, 0.06f, 0.09f};
    Vec3 ambientColor{0.25f, 0.25f, 0.3f}; // light that reaches everything
    float fogStart = 5.0f;
    float fogEnd = 24.0f;
    // Plays again and again. When a script chooses another one, the old one fades out.
    AssetId music = AssetId::None;
    float musicVolume = 0.5f;
};

} // namespace engine
