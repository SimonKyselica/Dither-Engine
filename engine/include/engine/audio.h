#pragma once

#include <memory>

#include "engine/api.h"
#include "engine/asset_id.h"
#include "engine/math.h"
#include "engine/speakers.h"
#include "engine/world.h"

namespace engine {

// Write only what should be different: PlaySound("sounds/step.wav", {.volume = 0.5f})
struct SoundOptions {
    float volume = 1.0f;
    float pitch = 1.0f;  // 2 is twice as high, and twice as fast
    float range = 15.0f; // the sound fades to nothing here
};

// Lets the player hear what happens in the world. The ears are where the Camera is:
// sounds from the left are louder on the left, and far ones are quieter.
//
// Besides the functions here, it plays everything that has a Sound component, and the
// music of the Environment. It exists only while the game is being played.
class Audio {
public:
    // Both must stay alive for as long as this.
    ENGINE_API Audio(World& world, Speakers& speakers);
    ENGINE_API ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // --- For game code. Scripts also have PlaySound, which is even shorter.

    // Plays a sound once. It follows the entity, or stays at this place.
    ENGINE_API void Play(AssetId sound, Entity at, const SoundOptions& options = {});
    ENGINE_API void Play(AssetId sound, Vec3 at, const SoundOptions& options = {});

    // Equally loud wherever the player is, for menus and voices in the head. The range
    // does not matter.
    ENGINE_API void PlayEverywhere(AssetId sound, const SoundOptions& options = {});

    // --- For the program that runs the game.

    // Call this once per frame, after everything has moved.
    ENGINE_API void Update(float dt);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// How loud a sound is on each side, for somebody who stands and looks like this.
struct Loudness {
    float left = 0.0f;
    float right = 0.0f;
};
ENGINE_API Loudness LoudnessAt(const Matrix4& ears, Vec3 sound, float volume, float range);

} // namespace engine
