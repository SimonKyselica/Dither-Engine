#pragma once

#include "engine/math.h"

namespace engine {

// The PS1 look. Every effect can be switched off or adjusted by itself.
struct RenderSettings {
    // Draw a small picture and scale it up with sharp pixels. When off, the
    // picture has the full size of the window or panel.
    bool lowResolution = true;
    int width = 320;
    int height = 240;

    // The PS1 could only place triangle corners on whole pixels, so moving
    // objects wobble. A larger step gives a stronger wobble.
    bool vertexSnapping = true;
    float snapStep = 1.0f; // in low-resolution pixels

    // The PS1 did not correct textures for depth, so they bend on surfaces that
    // lead away from the camera.
    bool textureWarping = true;
    float warpAmount = 1.0f; // 0 = correct, 1 = PS1

    // 32 levels each of red, green and blue instead of 256.
    bool colorReduction = true;
    // Hides the steps between those levels with a fine pixel pattern.
    bool dithering = true;

    // Shrink textures and limit their colours.
    bool smallTextures = true;
    int textureSize = 64;
    int textureColors = 16;

    // Light is worked out per triangle corner and blended in between.
    bool lighting = true;
    Vec3 ambientColor{0.25f, 0.25f, 0.3f}; // light that reaches everything

    // Distant things fade into the sky colour, and nothing beyond the fog is
    // drawn at all.
    bool fog = true;
    float fogStart = 5.0f;
    float fogEnd = 24.0f;
    Vec3 skyColor{0.05f, 0.06f, 0.09f};
};

} // namespace engine
