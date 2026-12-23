#pragma once

namespace engine {

// The PS1 look of the whole game. Every effect can be switched off or adjusted
// by itself.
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

    // Distant things fade into the sky colour, and nothing beyond the fog is
    // drawn at all. The distances and colours belong to the scene: see
    // Environment.
    bool fog = true;

    // The bones of characters move only this often, as in many PS1 games. Everything
    // else stays smooth.
    bool choppyAnimation = true;
    int posesPerSecond = 15;
    // What UpdateAnimations wants to know.
    float AnimationRate() const {
        return choppyAnimation ? static_cast<float>(posesPerSecond) : 0.0f;
    }
};

} // namespace engine
