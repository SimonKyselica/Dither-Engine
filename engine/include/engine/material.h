#pragma once

#include "engine/asset_id.h"
#include "engine/math.h"

namespace engine {

// How the surface of an object looks.
struct Material {
    enum class Blend {
        Solid,  // ignores see-through pixels
        Cutout, // leaves out see-through pixels, for fences and leaves
        Glass,  // everything behind it shines through
        Glow,   // adds its colour to what is behind it, for fire and light rays
    };

    AssetId texture = AssetId::None; // None = plain white
    Vec3 tint{1.0f, 1.0f, 1.0f};
    Blend blend = Blend::Cutout;
    float opacity = 0.5f;  // only for Glass and Glow
    bool lit = true;       // false = always full brightness
    bool twoSided = false; // can also be seen from behind
};

} // namespace engine
