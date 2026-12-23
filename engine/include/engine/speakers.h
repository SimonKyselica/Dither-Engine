#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "engine/api.h"
#include "engine/asset_id.h"

namespace engine {

// How a sound is played.
struct Voice {
    float left = 1.0f; // the volume on each side
    float right = 1.0f;
    float pitch = 1.0f;    // 2 is twice as high, and twice as fast
    bool loop = false;     // starts again at the end, without a gap
    bool onePoint = false; // both sides of a stereo file come from the same place
};

// Mixes sounds and sends them to the speakers of the computer. A program has one of
// these for as long as it runs. It knows nothing about the world: Audio decides what is
// played, how loud, and from which side.
//
// No raylib type appears in this header, just as in renderer.h.
class Speakers {
public:
    // Gives the contents of a sound file, or nothing if it cannot be read. That is
    // AssetLibrary::ReadSound.
    using Reader = std::function<std::optional<std::string>(AssetId file)>;

    ENGINE_API explicit Speakers(Reader read);
    ENGINE_API ~Speakers();
    Speakers(const Speakers&) = delete;
    Speakers& operator=(const Speakers&) = delete;

    // Without this, or if it returns false because the computer has no sound, everything
    // works as usual but nobody hears it.
    ENGINE_API bool Open();

    // Returns a number for the functions below, or 0 if the sound cannot be played. The
    // file is read when it is needed for the first time.
    ENGINE_API int Play(AssetId sound, const Voice& voice = {});
    ENGINE_API void Change(int number, const Voice& voice);
    ENGINE_API void Stop(int number);
    ENGINE_API bool IsPlaying(int number) const;

    // Stops everything for a while, and the music too.
    ENGINE_API void Pause(bool paused);

    // Music is a file that is too long to be read all at once. Only one piece plays at a
    // time, and it starts again at the end. Without Open, there is no music.
    ENGINE_API void PlayMusic(AssetId file); // None for silence
    ENGINE_API void SetMusicVolume(float volume);

    // Call this once per frame. It reads the next bit of the music. Sounds come to their
    // end here if there is no sound device that plays them.
    ENGINE_API void Update(float dt);

    // How long a sound is in seconds, or 0 if it cannot be read.
    ENGINE_API float LengthOf(AssetId sound);

    // Reads the file again next time, because it has changed.
    ENGINE_API void Forget(AssetId sound);
    ENGINE_API void ForgetAll();

    // The next part of what is heard, without the music: `frames` pairs of numbers for
    // the left and the right side. The sound device calls this, and so do the tests.
    static constexpr int kFramesPerSecond = 44100;
    ENGINE_API void Mix(float* samples, int frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine
