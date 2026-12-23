// Listens to the numbers that go to the sound device, so no device is needed.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/audio.h"
#include "engine/log.h"

#include "wav.h"

using namespace engine;

namespace {

const AssetId kTone = Asset("sounds/tone.wav"); // one side, 0.5 loud, half a second
const AssetId kStereo = Asset("sounds/stereo.wav");
const AssetId kSlow = Asset("sounds/slow.wav"); // half as many numbers per second
const AssetId kBroken = Asset("sounds/broken.ogg");

std::optional<std::string> ReadTestSound(AssetId file) {
    if (file == kTone) {
        return Wav({0.5f}, 0.5f);
    }
    if (file == kStereo) {
        return Wav({0.8f, 0.4f}, 0.5f);
    }
    if (file == kSlow) {
        return Wav({0.5f}, 0.5f, 22050);
    }
    return file == kBroken ? std::optional<std::string>("this is no sound") : std::nullopt;
}

struct Heard {
    float left = 0.0f;
    float right = 0.0f;
};

// Goes on by some time, and returns the last moment of it.
Heard Listen(Speakers& speakers, float seconds) {
    const int frames = static_cast<int>(std::lround(seconds * Speakers::kFramesPerSecond));
    std::vector<float> samples(static_cast<std::size_t>(frames) * 2, 99.0f);
    speakers.Mix(samples.data(), frames);
    return {samples[samples.size() - 2], samples[samples.size() - 1]};
}

void CheckHeard(Heard heard, float left, float right) {
    CHECK(heard.left == doctest::Approx(left).epsilon(0.01).scale(1));
    CHECK(heard.right == doctest::Approx(right).epsilon(0.01).scale(1));
}

struct ErrorCounter {
    int count = 0;
    ErrorCounter() {
        SetLogHandler([this](LogLevel level, const std::string&) {
            count += level == LogLevel::Error;
        });
    }
    ~ErrorCounter() { SetLogHandler(nullptr); }
};

// Somebody who stands in the middle of the world and looks along -Z.
struct Room {
    World world;
    Speakers speakers{ReadTestSound};
    Entity camera = world.CreateEntity("Camera");
    Audio audio{world, speakers};
    Room() { world.Add<Camera>(camera); }

    Entity ObjectAt(Vec3 position) {
        const Entity entity = world.CreateEntity("Object");
        world.Get<Transform>(entity).position = position;
        return entity;
    }
};

} // namespace

TEST_CASE("speakers play a sound to its end") {
    Speakers speakers(ReadTestSound);
    CheckHeard(Listen(speakers, 0.1f), 0.0f, 0.0f);
    const int number = speakers.Play(kTone);
    REQUIRE(number != 0);
    CHECK(speakers.LengthOf(kTone) == doctest::Approx(0.5f));
    CheckHeard(Listen(speakers, 0.4f), 0.5f, 0.5f);
    CHECK(speakers.IsPlaying(number));
    CheckHeard(Listen(speakers, 0.2f), 0.0f, 0.0f);
    CHECK_FALSE(speakers.IsPlaying(number));
}

TEST_CASE("speakers mix, repeat, and change the pitch") {
    Speakers speakers(ReadTestSound);
    SUBCASE("two sounds are louder than one") {
        speakers.Play(kTone, {.left = 0.5f, .right = 0.0f});
        speakers.Play(kStereo);
        CheckHeard(Listen(speakers, 0.1f), 0.25f + 0.8f, 0.4f);
    }
    SUBCASE("a sound from one point has no sides of its own") {
        speakers.Play(kStereo, {.onePoint = true});
        CheckHeard(Listen(speakers, 0.1f), 0.6f, 0.6f);
    }
    SUBCASE("a loop goes on until somebody stops it") {
        const int number = speakers.Play(kTone, {.loop = true});
        CheckHeard(Listen(speakers, 3.2f), 0.5f, 0.5f);
        speakers.Stop(number);
        CHECK_FALSE(speakers.IsPlaying(number));
        CheckHeard(Listen(speakers, 0.1f), 0.0f, 0.0f);
    }
    SUBCASE("twice as high is twice as short") {
        const int number = speakers.Play(kTone, {.pitch = 2.0f});
        Listen(speakers, 0.2f);
        CHECK(speakers.IsPlaying(number));
        Listen(speakers, 0.1f);
        CHECK_FALSE(speakers.IsPlaying(number));
    }
    SUBCASE("files with fewer numbers per second are not faster") {
        const int number = speakers.Play(kSlow);
        Listen(speakers, 0.45f);
        CHECK(speakers.IsPlaying(number));
        Listen(speakers, 0.1f);
        CHECK_FALSE(speakers.IsPlaying(number));
    }
    SUBCASE("a pause keeps the place") {
        const int number = speakers.Play(kTone);
        Listen(speakers, 0.4f);
        speakers.Pause(true);
        CheckHeard(Listen(speakers, 5.0f), 0.0f, 0.0f);
        CHECK(speakers.IsPlaying(number));
        speakers.Pause(false);
        CheckHeard(Listen(speakers, 0.05f), 0.5f, 0.5f);
    }
}

TEST_CASE("the volume never jumps, because that would click") {
    Speakers speakers(ReadTestSound);
    const int number = speakers.Play(kTone, {.loop = true});
    Listen(speakers, 0.05f);
    speakers.Change(number, {.left = 0.0f, .right = 0.5f, .loop = true});
    std::vector<float> samples(2000);
    speakers.Mix(samples.data(), 1000);
    float largest = std::abs(samples[0] - 0.5f);
    for (std::size_t i = 2; i < samples.size(); i += 2) {
        largest = std::max(largest, std::abs(samples[i] - samples[i - 2]));
    }
    CHECK(largest < 0.01f);
    CheckHeard({samples[1998], samples[1999]}, 0.0f, 0.25f);
}

TEST_CASE("sounds that cannot be read say so only once") {
    Speakers speakers(ReadTestSound);
    const ErrorCounter errors;
    for (int i = 0; i < 3; ++i) {
        CHECK(speakers.Play(kBroken) == 0);
        CHECK(speakers.Play(Asset("sounds/nothing.wav")) == 0);
    }
    CHECK(errors.count == 2);
    CHECK(speakers.Play(AssetId::None) == 0);
    CHECK(errors.count == 2);
    speakers.Forget(kBroken); // the file has changed, so try again
    CHECK(speakers.Play(kBroken) == 0);
    CHECK(errors.count == 3);
}

TEST_CASE("speakers survive hundreds of sounds at once") {
    Speakers speakers(ReadTestSound);
    int played = 0;
    for (int i = 0; i < 500; ++i) {
        played += speakers.Play(kTone) != 0;
    }
    CHECK(played == 64);
    Listen(speakers, 1.0f);
    CHECK(speakers.Play(kTone) != 0); // there is room again
}

TEST_CASE("sounds come from the right side and get quieter") {
    const Matrix4 ears; // looks along -Z
    const auto [left, right] = LoudnessAt(ears, {5, 0, 0}, 1.0f, 20.0f);
    CHECK(right > left * 3.0f);
    const Loudness mirrored = LoudnessAt(ears, {-5, 0, 0}, 1.0f, 20.0f);
    CHECK(mirrored.left == doctest::Approx(right));
    CHECK(mirrored.right == doctest::Approx(left));
    const Loudness ahead = LoudnessAt(ears, {0, 0, -5}, 1.0f, 20.0f);
    CHECK(ahead.left == doctest::Approx(ahead.right));
    CHECK(LoudnessAt(ears, {0, 0, -10}, 1.0f, 20.0f).left < ahead.left);
    CHECK(LoudnessAt(ears, {0, 0, -20}, 1.0f, 20.0f).left == 0.0f);
    CHECK(LoudnessAt(ears, {}, 0.7f, 20.0f).left == doctest::Approx(0.7f));
    // Turned around, everything is on the other side.
    const Matrix4 turned = ToMatrix({.rotation = {0, 180, 0}});
    CHECK(LoudnessAt(turned, {5, 0, 0}, 1.0f, 20.0f).left == doctest::Approx(right));
}

TEST_CASE("a sound follows its entity") {
    Room room;
    const Entity enemy = room.ObjectAt({-4, 0, 0});
    room.audio.Play(kTone, enemy, {.range = 10.0f});
    Heard heard = Listen(room.speakers, 0.05f);
    CHECK(heard.left > heard.right * 2.0f);
    room.world.Get<Transform>(enemy).position = {4, 0, 0};
    room.audio.Update(0.0f);
    heard = Listen(room.speakers, 0.05f);
    CHECK(heard.right > heard.left * 2.0f);
    // It ends normally where the entity was, even if that is gone.
    room.world.DestroyEntity(enemy);
    room.audio.Update(0.0f);
    CHECK(Listen(room.speakers, 0.05f).right == doctest::Approx(heard.right));
}

TEST_CASE("sounds can also stay at a place, or be everywhere") {
    Room room;
    room.audio.Play(kTone, Vec3{0, 0, 100});
    CheckHeard(Listen(room.speakers, 0.05f), 0.0f, 0.0f); // too far away
    room.audio.PlayEverywhere(kStereo, {.volume = 0.5f, .range = 0.0f});
    CheckHeard(Listen(room.speakers, 0.05f), 0.4f, 0.2f);
}

TEST_CASE("Sound components play while the game runs") {
    Room room;
    const Entity radio = room.ObjectAt({});
    auto& sound = room.world.Add<Sound>(radio);
    sound.file = kTone;

    SUBCASE("in a loop") {
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 2.05f), 0.5f, 0.5f);
        sound.volume = 0.5f;
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 0.05f), 0.25f, 0.25f);
        sound.playing = false;
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 0.05f), 0.0f, 0.0f);
        sound.playing = true;
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 0.05f), 0.25f, 0.25f);
        room.world.DestroyEntity(radio);
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 0.05f), 0.0f, 0.0f);
    }
    SUBCASE("once") {
        sound.loop = false;
        room.audio.Update(0.0f);
        Listen(room.speakers, 0.6f);
        CHECK(sound.playing);
        room.audio.Update(0.0f);
        CHECK_FALSE(sound.playing);
        room.audio.Update(0.0f);
        CheckHeard(Listen(room.speakers, 0.05f), 0.0f, 0.0f);
    }
    SUBCASE("without a sound device, time goes on too") {
        sound.loop = false;
        for (int i = 0; i < 40; ++i) {
            room.audio.Update(1.0f / 60.0f);
        }
        CHECK_FALSE(sound.playing);
    }
}

TEST_CASE("everything is silent when the game ends") {
    World world;
    Speakers speakers(ReadTestSound);
    const Entity radio = world.CreateEntity("Radio");
    world.Add<Camera>(radio);
    world.Add<Sound>(radio).file = kTone;
    {
        Audio audio(world, speakers);
        audio.PlayEverywhere(kStereo);
        audio.Update(0.0f);
        CHECK(Listen(speakers, 0.05f).left > 1.0f);
    }
    CheckHeard(Listen(speakers, 0.05f), 0.0f, 0.0f);
}
